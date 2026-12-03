#include "application_image.h"
#include "kernel_address.h"

extern unsigned char __app_data0_start[], __app_data1_start[];

const application_image_t application_image =
#include "application.image.inc"
;

static bool immutable_valid(const application_immutable_t *region,
    vaddr_t start, vaddr_t limit, uint64_t offset) {
  paddr_t pa;
  uint64_t size = region->mapping_end - region->start;
  return region->start == start && region->capacity_end == limit &&
      start < region->end && region->end <= region->mapping_end &&
      region->mapping_end <= limit &&
      size == ((region->end - start + EL0_APP_PAGE_SIZE - 1U) &
               ~(uint64_t)(EL0_APP_PAGE_SIZE - 1U)) &&
      region->payload_offset == offset &&
      region->backing == __app_payload_start + offset &&
      kernel_pointer_physical(region->backing, size, &pa) &&
      (pa & (EL0_APP_PAGE_SIZE - 1U)) == 0;
}

bool application_image_valid(void) {
  const application_image_t *a = &application_image;
  uint64_t text_size = a->text.mapping_end - a->text.start;
  uint64_t constant_size = a->constants.mapping_end - a->constants.start;
  uint64_t payload_size = (uintptr_t)__app_payload_end -
      (uintptr_t)__app_payload_start;
  paddr_t pa;
  return immutable_valid(&a->text, EL0_APP_TEXT_VA, EL0_APP_TEXT_TOP, 0) &&
      immutable_valid(&a->constants, EL0_APP_RODATA_VA, EL0_APP_RODATA_TOP,
                      text_size) &&
      a->entry >= a->text.start && a->entry < a->text.end &&
      !(a->entry & 3U) && a->data_start == EL0_APP_DATA_VA &&
      a->data_offset == text_size + constant_size &&
      a->data_size <= EL0_APP_DATA_TOP - a->data_start &&
      a->data_template == __app_payload_start + a->data_offset &&
      a->payload_size == payload_size &&
      a->data_offset + a->data_size == payload_size &&
      kernel_pointer_physical(__app_payload_start, payload_size, &pa) &&
      a->bss.start >= a->data_start + a->data_size &&
      a->bss.start <= a->bss.end && a->bss.end <= EL0_APP_DATA_TOP &&
      a->writable.start == EL0_APP_DATA_VA &&
      a->writable.end == EL0_APP_DATA_TOP &&
      a->stack.start == EL0_STACK_VA && a->stack.end == EL0_STACK_TOP;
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
