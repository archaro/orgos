#include "application_image.h"
#include "kernel_address.h"
#include "string.h"
#include "application.build.h"

#include "application.catalogue.inc"
static bool available;

static bool immutable_valid(const application_immutable_t *region,
    vaddr_t start, vaddr_t limit, uint64_t offset, uint64_t payload_size,
    bool allow_empty, const unsigned char *payload) {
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
      region->backing == payload + offset &&
      kernel_pointer_physical(region->backing, size, &pa) &&
      (pa & (EL0_APP_PAGE_SIZE - 1U)) == 0;
}

static bool descriptor_valid(const application_t *application,
    const application_image_t *a) {
  if (!application || !a) return false;
  const application_image_t *canonical=&application->image;
  const unsigned char *payload=application->payload_start;
  uintptr_t first = (uintptr_t)payload;
  uintptr_t end = (uintptr_t)application->payload_end;
  paddr_t pa;
  if (!a || memcmp(&a->identity, &canonical->identity,
          sizeof(a->identity)) || end <= first ||
      end - first > EL0_APP_TEXT_BYTES + EL0_APP_RODATA_BYTES +
          EL0_APP_DATA_BYTES ||
      a->payload_size != end - first ||
      !kernel_pointer_physical(payload, end - first, &pa) ||
      (pa & (EL0_APP_PAGE_SIZE - 1U)) ||
      !immutable_valid(&a->text, EL0_APP_TEXT_VA, EL0_APP_TEXT_TOP, 0,
                       end - first, false,payload))
    return false;
  // Only derive offsets and pointers after bounds checks. Malformed copies
  // must not wrap a size or manufacture an out-of-payload C pointer.
  uint64_t text_size = a->text.mapping_end - a->text.start;
  if (!immutable_valid(&a->constants, EL0_APP_RODATA_VA,
          EL0_APP_RODATA_TOP, text_size, end - first, true,payload))
    return false;
  uint64_t immutable_size = text_size +
      a->constants.mapping_end - a->constants.start;
  // Compare every canonical field, including otherwise structurally valid
  // entry/content/BSS substitutions. Padding bytes are not compared.
  if (a->entry!=canonical->entry || a->text.end!=canonical->text.end ||
      a->constants.end!=canonical->constants.end ||
      a->bss.start!=canonical->bss.start || a->bss.end!=canonical->bss.end)
    return false;
  return a->entry >= a->text.start && a->entry < a->text.end &&
      !(a->entry & 3U) && a->data_start == EL0_APP_DATA_VA &&
      a->data_offset == immutable_size &&
      a->data_offset <= a->payload_size &&
      a->data_size == a->payload_size - a->data_offset &&
      a->data_size <= EL0_APP_DATA_BYTES &&
      a->data_template == payload + a->data_offset &&
      a->bss.start >= a->data_start + a->data_size &&
      a->bss.start <= a->bss.end && a->bss.end <= EL0_APP_DATA_TOP &&
      a->writable.start == EL0_APP_DATA_VA &&
      a->writable.end == EL0_APP_DATA_TOP &&
      a->stack.start == EL0_STACK_VA && a->stack.end == EL0_STACK_TOP;
}

static bool selector_valid(const application_t *application) {
  const char *expected=application->selector==APPLICATION_CONSOLE ? "console" :
      application->selector==APPLICATION_DIAGNOSTIC ? "diagnostic" : NULL;
  if (!expected || !application->name) return false;
  const char *name=application->name;
  while (*expected && *name==*expected) {name++;expected++;}
  return !*name && !*expected;
}

static bool catalogue_valid(const application_t *entries,unsigned int count) {
  if (!entries || !count || count!=APPLICATION_BUILD_COUNT || count>APPLICATION_CATALOGUE_CAPACITY) return false;
  paddr_t storage;
  uintptr_t first=(uintptr_t)__application_storage_start;
  uintptr_t end=(uintptr_t)__application_storage_end;
  if (end<=first || !kernel_pointer_physical((const void *)first,end-first,
          &storage) || (storage & (EL0_APP_PAGE_SIZE-1))) return false;
  unsigned int mask=0;
  uintptr_t previous=first;
  for (unsigned int n=0;n<count;n++) {
    const application_t *a=&entries[n];
    uintptr_t begin=(uintptr_t)a->payload_start,limit=(uintptr_t)a->payload_end;
    if (!selector_valid(a) || begin!=((previous+4095)&~(uintptr_t)4095) ||
        limit>end || limit<=begin ||
        (begin & (EL0_APP_PAGE_SIZE-1)) || !descriptor_valid(a,&a->image))
      return false;
    mask |= 1U<<a->selector;previous=limit;
    for (unsigned int other=0;other<n;other++) {
      const application_t *b=&entries[other];
      if (a->selector==b->selector ||
          (begin<(uintptr_t)b->payload_end &&
           (uintptr_t)b->payload_start<limit)) return false;
    }
  }
  return previous==end && mask==APPLICATION_BUILD_MASK;
}

bool application_catalogue_init(void) {
  if (available || !catalogue_valid(catalogue,sizeof(catalogue)/sizeof(catalogue[0]))) return false;
  available=true;return true;
}
unsigned int application_catalogue_count(void) {
  return available ? sizeof(catalogue)/sizeof(catalogue[0]) : 0;
}
const application_t *application_catalogue_at(unsigned int index) {
  return index<application_catalogue_count() ? &catalogue[index] : NULL;
}
const application_t *application_catalogue_lookup(application_selector_t selector) {
  for (unsigned int n=0;n<application_catalogue_count();n++)
    if (catalogue[n].selector==selector) return &catalogue[n];
  return NULL;
}
bool application_catalogue_contains(const application_t *application) {
  uintptr_t pointer=(uintptr_t)application,first=(uintptr_t)catalogue;
  return available && pointer>=first && pointer-first<sizeof(catalogue) &&
      (pointer-first)%sizeof(catalogue[0])==0;
}
const application_t *application_image_owner(const application_image_t *image) {
  uintptr_t p=(uintptr_t)image;
  if (p<offsetof(application_t,image)) return NULL;
  const application_t *a=(const application_t *)(p-offsetof(application_t,image));
  return application_catalogue_contains(a) ? a : NULL;
}
bool application_image_valid(const application_image_t *image) {
  return application_image_owner(image)!=NULL;
}
bool application_image_descriptor_valid(const application_t *application,
    const application_image_t *image) {
  return application_catalogue_contains(application) &&
      descriptor_valid(application,image);
}
