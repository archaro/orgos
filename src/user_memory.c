#include "user_memory.h"
#include "el0_context.h"
#include "application_image.h"
#include "string.h"

// The fixed, sealed user topology is constructed and checked by the MMU.
// The context owner admits its live identity; only then resolve the trusted
// backing by ID. Never translate or cast the supplied user VA to a pointer.
typedef struct {
  const unsigned char *readable;
  unsigned char *writable; // Always NULL for immutable constants.
} resolved_t;

static bool resolve(unsigned int id, vaddr_t address, size_t length,
    user_memory_access_t access, resolved_t *result) {
  if ((access != USER_MEMORY_READ && access != USER_MEMORY_WRITE) ||
      !length || !el0_context_user_memory_ready(id))
    return false;
  // Foreground, synchronous and nonreentrant: no reset/reuse can intervene
  // between ownership admission and this copied workload observation.
  el0_context_info_t info;
  if (!el0_context_get_info(id, &info) ||
      (info.workload != EL0_WORKLOAD_DIAGNOSTIC &&
       info.workload != EL0_WORKLOAD_APPLICATION))
    return false;
  vaddr_t start, end;
  unsigned char *writable = NULL;
  const unsigned char *readable;
  if (address >= EL0_STACK_VA && address < EL0_STACK_TOP) {
    start = EL0_STACK_VA; end = EL0_STACK_TOP;
    readable = writable = el0_stack_backing(id);
  } else if (info.workload == EL0_WORKLOAD_APPLICATION &&
      address >= application_image.writable.start &&
      address < application_image.writable.end) {
    start = application_image.writable.start;
    end = application_image.writable.end;
    // Sealed mappings bind every page of this contiguous private extent.
    // A copy may cross internal page boundaries, never the region end.
    readable = writable = application_data_backing(id);
  } else if (info.workload == EL0_WORKLOAD_APPLICATION &&
      address >= application_image.constants.start &&
      address < application_image.constants.end) {
    start = application_image.constants.start;
    end = application_image.constants.end; // Logical content, not padding.
    readable = application_image.constants.backing;
  } else {
    return false;
  }
  if (!readable || length > end - address ||
      (access == USER_MEMORY_WRITE && !writable))
    return false;
  size_t offset = (size_t)(address - start);
  *result = (resolved_t){.readable = readable + offset,
      .writable = writable ? writable + offset : NULL};
  return true;
}

bool user_memory_validate(unsigned int id, vaddr_t address, size_t length,
    user_memory_access_t access) {
  resolved_t region;
  return resolve(id, address, length, access, &region);
}

bool user_memory_copy_from(unsigned int id, void *destination,
    vaddr_t source, size_t length) {
  if (!destination)
    return false;
  resolved_t region;
  if (!resolve(id, source, length, USER_MEMORY_READ, &region))
    return false;
  memcpy(destination, region.readable, length);
  return true;
}

bool user_memory_copy_to(unsigned int id, vaddr_t destination,
    const void *source, size_t length) {
  if (!source)
    return false;
  resolved_t region;
  if (!resolve(id, destination, length, USER_MEMORY_WRITE, &region))
    return false;
  memcpy(region.writable, source, length);
  return true;
}
