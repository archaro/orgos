#include "user_space.h"
#include "kernel_map.h"
#include "kernel_address.h"
#include "development_config.h"
#include "process_limits.h"
#include "user_space_factory.h"

// Two linked development roots serve the separate serial EL0 diagnostic.
#if ORGOS_DEVELOPMENT
static uint64_t pages[LEGACY_USER_SPACE_COUNT][KERNEL_USER_TABLES][MMU_TABLE_ENTRIES]
    __attribute__((aligned(4096)));
static mmu_table_ref_t refs[LEGACY_USER_SPACE_COUNT][KERNEL_USER_TABLES];
static mmu_address_space_t spaces[LEGACY_USER_SPACE_COUNT];
#endif
static const kernel_layout_t *linked_layout;
extern unsigned char __el0_stack_bottom[], __el0_stack_top[];
extern unsigned char __el0_stack1_bottom[], __el0_stack1_top[];
extern unsigned char __app_data0_start[], __app_data0_end[];
extern unsigned char __app_data1_start[], __app_data1_end[];
extern char __el0_text_start[], __el0_text_end[];

// Independent immutable provenance: never derived from supplied descriptions,
// their table references, or the leaf descriptors produced by the builder.
static const struct {
  unsigned char *stack_start, *stack_end, *data_start, *data_end;
} backing[LEGACY_USER_SPACE_COUNT] = {
  {__el0_stack_bottom, __el0_stack_top, __app_data0_start, __app_data0_end},
  {__el0_stack1_bottom, __el0_stack1_top, __app_data1_start, __app_data1_end}
};
#if ORGOS_DEVELOPMENT
static const application_t *serial_application;
static user_space_t descriptions[LEGACY_USER_SPACE_COUNT] = {
  {.space = &spaces[0], .tables = refs[0]},
  {.space = &spaces[1], .tables = refs[1]}
};

const user_space_t *user_space_static(unsigned int slot) {
  // Fields are complete only after the single boot initializer.
  return slot < LEGACY_USER_SPACE_COUNT ? &descriptions[slot] : NULL;
}
#else
const user_space_t *user_space_static(unsigned int slot) {
  (void)slot; return NULL;
}
#endif

static bool linked_backing(unsigned char *first, unsigned char *last,
    uint64_t bytes, user_backing_t *result) {
  uintptr_t start = (uintptr_t)first, end = (uintptr_t)last;
  paddr_t pa;
  if (!first || end < start || end - start != bytes ||
      (start & (MMU_PAGE_SIZE - 1U)) ||
      !kernel_pointer_physical(first, bytes, &pa) ||
      (pa & (MMU_PAGE_SIZE - 1U)) || bytes > UINT64_MAX - pa)
    return false;
  *result = (user_backing_t){{pa, pa + bytes}, first};
  return true;
}

static bool same_range(kernel_range_t a, kernel_range_t b) {
  return a.start == b.start && a.end == b.end;
}

#if ORGOS_DEVELOPMENT
static bool overlaps(kernel_range_t a, kernel_range_t b) {
  return a.start < b.end && b.start < a.end;
}

#endif

bool user_space_reservations_valid(const kernel_layout_t *layout) {
  if (!layout) return false;
  for (unsigned int i = 0; i < LEGACY_USER_SPACE_COUNT; i++) {
    user_backing_t stack, data;
    if (!linked_backing(backing[i].stack_start, backing[i].stack_end,
            EL0_STACK_BYTES, &stack) ||
        !linked_backing(backing[i].data_start, backing[i].data_end,
            EL0_APP_DATA_BYTES, &data) ||
        !same_range(stack.physical, layout->static_stacks[i]) ||
        !same_range(data.physical, layout->static_data[i]))
      return false;
  }
  return true;
}

#if ORGOS_DEVELOPMENT
static bool owner_valid(const user_space_t *d, unsigned int owner) {
  user_backing_t stack, data;
  if (!linked_layout || !d || owner >= LEGACY_USER_SPACE_COUNT ||
      d->space != &spaces[owner] || (!application_catalogue_contains(serial_application) ||
       d->image != &serial_application->image) ||
      d->tables != refs[owner] ||
      !linked_backing(backing[owner].stack_start, backing[owner].stack_end,
          EL0_STACK_BYTES, &stack) ||
      !linked_backing(backing[owner].data_start, backing[owner].data_end,
          EL0_APP_DATA_BYTES, &data) ||
      d->stack.alias != stack.alias || d->writable.alias != data.alias ||
      !same_range(d->stack.physical, stack.physical) ||
      !same_range(d->writable.physical, data.physical) ||
      !same_range(stack.physical, linked_layout->static_stacks[owner]) ||
      !same_range(data.physical, linked_layout->static_data[owner]) ||
      overlaps(stack.physical, data.physical) ||
      d->diagnostic.range.start != (uintptr_t)__el0_text_start ||
      d->diagnostic.range.end != (uintptr_t)__el0_text_end ||
      d->diagnostic.physical != (uintptr_t)__el0_text_start ||
      d->diagnostic.executable != !!ORGOS_DEVELOPMENT)
    return false;
  paddr_t table_base;
  // One complete direct-map extent pins both owners' distinct fixed pages.
  // This checks PA exclusivity without quadratic peer-registration scans.
  if (!kernel_pointer_physical(pages, sizeof(pages), &table_base) ||
      (table_base & (MMU_PAGE_SIZE - 1U)) ||
      table_base < linked_layout->bss.start ||
      table_base > linked_layout->bss.end ||
      sizeof(pages) > linked_layout->bss.end - table_base)
    return false;
  for (unsigned int i = 0; i < LEGACY_USER_SPACE_COUNT; i++) {
    if (overlaps(stack.physical, linked_layout->static_data[i]) ||
        overlaps(data.physical, linked_layout->static_stacks[i]) ||
        (i != owner &&
         (overlaps(stack.physical, linked_layout->static_stacks[i]) ||
          overlaps(data.physical, linked_layout->static_data[i]))) ||
        overlaps((kernel_range_t){table_base, table_base + sizeof(pages)},
            linked_layout->static_stacks[i]) ||
        overlaps((kernel_range_t){table_base, table_base + sizeof(pages)},
            linked_layout->static_data[i]))
      return false;
  }
  for (unsigned int t = 0; t < KERNEL_USER_TABLES; t++) {
    const mmu_table_ref_t *r = &d->tables[t];
    if (r->entries != pages[owner][t] ||
        r->level != (t == 0 ? 1U : t == 2 || t == 4 ? 3U : 2U) ||
        r->physical != table_base +
            (owner * KERNEL_USER_TABLES + t) * MMU_PAGE_SIZE)
      return false;
  }
  const mmu_address_space_t *space = d->space;
  if (space->state != MMU_SPACE_EMPTY &&
      (space->tables != d->tables ||
       space->table_count != KERNEL_USER_TABLES ||
       space->root_physical != d->tables[0].physical))
    return false;
  return true;
}

#endif

bool user_space_owned(const user_space_t *d) {
  if (!d) return false;
#if ORGOS_DEVELOPMENT
  for (unsigned int i = 0; i < LEGACY_USER_SPACE_COUNT; i++)
    if (d->space == &spaces[i]) return owner_valid(d, i);
#endif
  return user_space_factory_owned(d, linked_layout);
}

bool user_space_policy_valid(const user_space_t *d) {
  return kernel_layout_valid(linked_layout) && user_space_owned(d) &&
      application_image_valid(d->image);
}

bool user_space_init(const kernel_layout_t *layout,
    const application_t *application) {
  if (linked_layout || !kernel_layout_valid(layout)) return false;
  linked_layout = layout;
#if ORGOS_DEVELOPMENT
  if (!application_catalogue_contains(application)) return false;
  serial_application=application;
  for (unsigned int i = 0; i < LEGACY_USER_SPACE_COUNT; i++) {
    descriptions[i].image=&application->image;
    for (unsigned int t = 0; t < KERNEL_USER_TABLES; t++) {
      paddr_t physical;
      if (!kernel_pointer_physical(pages[i][t], MMU_PAGE_SIZE, &physical))
        return false;
      refs[i][t] = (mmu_table_ref_t){pages[i][t], physical,
          t == 0 ? 1U : t == 2 || t == 4 ? 3U : 2U};
    }
    if (!linked_backing(backing[i].stack_start, backing[i].stack_end,
            EL0_STACK_BYTES, &descriptions[i].stack) ||
        !linked_backing(backing[i].data_start, backing[i].data_end,
            EL0_APP_DATA_BYTES, &descriptions[i].writable))
      return false;
    descriptions[i].diagnostic = (user_diagnostic_mapping_t){
      {(uintptr_t)__el0_text_start, (uintptr_t)__el0_text_end},
      (uintptr_t)__el0_text_start, !!ORGOS_DEVELOPMENT};
  }
  return user_space_owned(&descriptions[0]) &&
      user_space_owned(&descriptions[1]);
#else
  (void)application;return true;
#endif
}


const kernel_layout_t *user_space_boot_layout(void) { return linked_layout; }
