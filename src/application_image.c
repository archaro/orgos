#include "process_limits.h"
#include "application_image.h"
#include "kernel_address.h"

extern unsigned char __app_data0_start[], __app_data0_end[];
extern unsigned char __app_data1_start[], __app_data1_end[];

const application_image_t application_image =
#include "application.image.inc"
;

static bool immutable_valid(const application_immutable_t *region,
    vaddr_t start, vaddr_t limit, uint64_t offset, uint64_t payload_size,
    bool allow_empty) {
  paddr_t pa;
  if (region->start != start || region->capacity_end != limit ||
      region->end < start || region->end > region->mapping_end ||
      region->mapping_end > limit ||
      (!allow_empty && region->end == start))
    return false;
  uint64_t size = region->mapping_end - start;
  uint64_t rounded = (region->end - start + EL0_APP_PAGE_SIZE - 1U) &
      ~(uint64_t)(EL0_APP_PAGE_SIZE - 1U);
  if (!rounded)
    rounded = EL0_APP_PAGE_SIZE;
  return size == rounded && offset <= payload_size &&
      size <= payload_size - offset &&
      region->payload_offset == offset &&
      region->backing == __app_payload_start + offset &&
      kernel_pointer_physical(region->backing, size, &pa) &&
      (pa & (EL0_APP_PAGE_SIZE - 1U)) == 0;
}

bool application_image_descriptor_valid(const application_image_t *a) {
  uintptr_t first = (uintptr_t)__app_payload_start;
  uintptr_t end = (uintptr_t)__app_payload_end;
  paddr_t pa;
  if (!a || end <= first ||
      end - first > EL0_APP_TEXT_BYTES + EL0_APP_RODATA_BYTES +
          EL0_APP_DATA_BYTES ||
      a->payload_size != end - first ||
      !kernel_pointer_physical(__app_payload_start, end - first, &pa) ||
      (pa & (EL0_APP_PAGE_SIZE - 1U)) ||
      !immutable_valid(&a->text, EL0_APP_TEXT_VA, EL0_APP_TEXT_TOP, 0,
                       end - first, false))
    return false;
  // Only derive offsets and pointers after bounds checks. Malformed copies
  // must not wrap a size or manufacture an out-of-payload C pointer.
  uint64_t text_size = a->text.mapping_end - a->text.start;
  if (!immutable_valid(&a->constants, EL0_APP_RODATA_VA,
          EL0_APP_RODATA_TOP, text_size, end - first, true))
    return false;
  uint64_t immutable_size = text_size +
      a->constants.mapping_end - a->constants.start;
  return a->entry >= a->text.start && a->entry < a->text.end &&
      !(a->entry & 3U) && a->data_start == EL0_APP_DATA_VA &&
      a->data_offset == immutable_size &&
      a->data_offset <= a->payload_size &&
      a->data_size == a->payload_size - a->data_offset &&
      a->data_size <= EL0_APP_DATA_BYTES &&
      a->data_template == __app_payload_start + a->data_offset &&
      a->bss.start >= a->data_start + a->data_size &&
      a->bss.start <= a->bss.end && a->bss.end <= EL0_APP_DATA_TOP &&
      a->writable.start == EL0_APP_DATA_VA &&
      a->writable.end == EL0_APP_DATA_TOP &&
      a->stack.start == EL0_STACK_VA && a->stack.end == EL0_STACK_TOP;
}

bool application_image_valid(void) {
  return application_image_descriptor_valid(&application_image);
}

void *application_data_backing(unsigned int id) {
  return id >= EL0_CONTEXT_COUNT ? NULL :
      id == 0 ? __app_data0_start : __app_data1_start;
}

paddr_t application_data_physical(unsigned int id) {
  paddr_t pa;
  const void *backing = application_data_backing(id);
  uintptr_t first = (uintptr_t)backing;
  uintptr_t end = id == 0 ? (uintptr_t)__app_data0_end :
      id == 1 ? (uintptr_t)__app_data1_end : 0;
  return backing && end >= first && end - first == EL0_APP_DATA_BYTES &&
      !(first & (EL0_APP_PAGE_SIZE - 1U)) &&
      kernel_pointer_physical(backing, EL0_APP_DATA_BYTES, &pa) &&
      !(pa & (EL0_APP_PAGE_SIZE - 1U)) ? pa : UINT64_MAX;
}
