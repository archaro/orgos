#include "application_image.h"
#include "kernel_address.h"

extern unsigned char __app_data0_start[], __app_data1_start[];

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

static bool descriptor_valid(const application_image_t *a) {
  uint64_t text_size = a->text.mapping_end - a->text.start;
  uint64_t constant_size = a->constants.mapping_end - a->constants.start;
  uint64_t payload_size = (uintptr_t)__app_payload_end -
      (uintptr_t)__app_payload_start;
  paddr_t pa;
  return payload_size <= EL0_APP_TEXT_TOP - EL0_APP_TEXT_VA +
          EL0_APP_RODATA_TOP - EL0_APP_RODATA_VA +
          EL0_APP_DATA_TOP - EL0_APP_DATA_VA &&
      a->payload_size == payload_size &&
      a->data_offset <= payload_size &&
      a->data_size == payload_size - a->data_offset &&
      immutable_valid(&a->text, EL0_APP_TEXT_VA, EL0_APP_TEXT_TOP, 0,
                      payload_size, false) &&
      immutable_valid(&a->constants, EL0_APP_RODATA_VA, EL0_APP_RODATA_TOP,
                      text_size, payload_size, true) &&
      a->entry >= a->text.start && a->entry < a->text.end &&
      !(a->entry & 3U) && a->data_start == EL0_APP_DATA_VA &&
      a->data_offset == text_size + constant_size &&
      a->data_size <= EL0_APP_DATA_TOP - a->data_start &&
      a->data_template == __app_payload_start + a->data_offset &&
      kernel_pointer_physical(__app_payload_start, payload_size, &pa) &&
      a->bss.start >= a->data_start + a->data_size &&
      a->bss.start <= a->bss.end && a->bss.end <= EL0_APP_DATA_TOP &&
      a->writable.start == EL0_APP_DATA_VA &&
      a->writable.end == EL0_APP_DATA_TOP &&
      a->stack.start == EL0_STACK_VA && a->stack.end == EL0_STACK_TOP;
}

bool application_image_valid(void) {
  return descriptor_valid(&application_image);
}

void *application_data_backing(unsigned int id) {
  return id >= EL0_CONTEXT_COUNT ? NULL :
      id == 0 ? __app_data0_start : __app_data1_start;
}

paddr_t application_data_physical(unsigned int id) {
  paddr_t pa;
  const void *backing = application_data_backing(id);
  return backing && kernel_pointer_physical(backing,
      EL0_APP_DATA_TOP - EL0_APP_DATA_VA, &pa) ? pa : UINT64_MAX;
}
