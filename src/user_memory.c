#include "user_memory.h"
#include "el0_context.h"
#include "string.h"

// The fixed, sealed user topology is constructed and checked by the MMU.
// The context owner admits its live identity; only then resolve the trusted
// backing by ID. Never translate or cast the supplied user VA to a pointer.
static void *resolve(unsigned int id, vaddr_t address, size_t length,
    user_memory_access_t access) {
  if ((access != USER_MEMORY_READ && access != USER_MEMORY_WRITE) ||
      !length || address < EL0_STACK_VA || address >= EL0_STACK_TOP ||
      length > EL0_STACK_TOP - address ||
      !el0_context_user_memory_ready(id))
    return NULL;
  unsigned char *backing = el0_stack_backing(id);
  if (!backing)
    return NULL;
  return backing + (size_t)(address - EL0_STACK_VA);
}

bool user_memory_validate(unsigned int id, vaddr_t address, size_t length,
    user_memory_access_t access) {
  return resolve(id, address, length, access) != NULL;
}

bool user_memory_copy_from(unsigned int id, void *destination,
    vaddr_t source, size_t length) {
  if (!destination)
    return false;
  const void *backing = resolve(id, source, length, USER_MEMORY_READ);
  if (!backing)
    return false;
  memcpy(destination, backing, length);
  return true;
}

bool user_memory_copy_to(unsigned int id, vaddr_t destination,
    const void *source, size_t length) {
  if (!source)
    return false;
  void *backing = resolve(id, destination, length, USER_MEMORY_WRITE);
  if (!backing)
    return false;
  memcpy(backing, source, length);
  return true;
}
