#include "kernel_map.h"
#include "application_image.h"
#include "kernel_address.h"

#define RAM_LIMIT (8ULL << 30)
#define PERIPHERAL_START 0xfc000000ULL
#define PERIPHERAL_END 0x100000000ULL
#define PCIE_START 0x600000000ULL
#define PCIE_END 0x604000000ULL

_Static_assert((EL0_STACK_VA & (MMU_L1_SIZE - 1U)) == 0,
               "Diagnostic stack starts a fresh L1 region");
_Static_assert(EL0_STACK_VA >= RAM_LIMIT &&
               EL0_STACK_TOP <= (1ULL << MMU_VA_BITS) &&
               (EL0_STACK_VA >= PCIE_END || EL0_STACK_TOP <= PCIE_START),
               "Diagnostic stack must be outside RAM and Device windows");
_Static_assert(EL0_STACK_TOP == EL0_STACK_VA + MMU_PAGE_SIZE,
               "Diagnostic stack is exactly one page");
_Static_assert(EL0_APP_DATA_TOP - EL0_APP_DATA_VA == MMU_PAGE_SIZE &&
               EL0_APP_DATA_TOP - EL0_STACK_VA <= MMU_BLOCK_SIZE,
               "Application fits the existing stack-window L3");

static bool range_valid(kernel_range_t range) {
  return range.start <= range.end &&
      ((range.start | range.end) & (MMU_PAGE_SIZE - 1U)) == 0;
}

static bool layout_valid(const kernel_layout_t *layout) {
  if (!layout || !application_image_valid())
    return false;
  paddr_t payload;
  if (!kernel_pointer_physical(__app_payload_start,
      application_image.payload_size, &payload))
    return false;
  const kernel_range_t ordered[] = {
    layout->text, layout->el0_text, layout->rodata, layout->data,
    layout->bss, layout->stack, layout->el0_stack[0], layout->el0_stack[1],
    layout->app_data[0], layout->app_data[1]
  };
  if (!range_valid(layout->kernel) || layout->kernel.start != 0x80000U ||
      layout->text.start < 0x80000U ||
      layout->kernel.start > layout->text.start ||
      layout->kernel.end != layout->app_data[1].end ||
      layout->kernel.end > MMU_BLOCK_SIZE)
    return false;
  for (unsigned int i = 0; i < sizeof(ordered) / sizeof(ordered[0]); i++) {
    if (!range_valid(ordered[i]) || ordered[i].start == ordered[i].end ||
        (i && ordered[i - 1U].end > ordered[i].start))
      return false;
  }
  return layout->app_payload.start == payload &&
      layout->app_data[0].start == application_data_physical(0) &&
      layout->app_data[1].start == application_data_physical(1) &&
      layout->app_payload.start >= layout->rodata.start &&
      layout->app_payload.end <= layout->rodata.end &&
      layout->app_payload.end - layout->app_payload.start ==
          application_image.payload_size &&
      range_valid(layout->app_text) && range_valid(layout->app_constants) &&
      layout->app_text.start == layout->app_payload.start &&
      layout->app_text.end == layout->app_constants.start &&
      layout->app_text.end - layout->app_text.start ==
          application_image.text.mapping_end - application_image.text.start &&
      layout->app_constants.end - layout->app_constants.start ==
          application_image.constants.mapping_end -
          application_image.constants.start &&
      layout->app_constants.end <= layout->app_payload.end &&
      layout->app_data[0].end - layout->app_data[0].start == MMU_PAGE_SIZE &&
      layout->app_data[1].end - layout->app_data[1].start == MMU_PAGE_SIZE &&
      layout->el0_text.end - layout->el0_text.start == MMU_PAGE_SIZE &&
      layout->el0_stack[0].end - layout->el0_stack[0].start == MMU_PAGE_SIZE &&
      layout->el0_stack[1].end - layout->el0_stack[1].start == MMU_PAGE_SIZE;
}

static bool in_range(vaddr_t address, kernel_range_t range) {
  return address >= range.start && address < range.end;
}

static bool ram_contains(const physmem_map_t *memory, paddr_t start,
    uint64_t size) {
  for (unsigned int i = 0; i < memory->bank_count; i++) {
    uint64_t base = memory->banks[i].address;
    uint64_t length = memory->banks[i].size;
    if (start >= base && start - base <= length &&
        size <= length - (start - base))
      return true;
  }
  return false;
}

static bool memory_valid(const physmem_map_t *memory) {
  if (!memory || !memory->bank_count ||
      memory->bank_count > FDT_MAX_MEMORY_BANKS)
    return false;
  uint64_t total = 0;
  for (unsigned int i = 0; i < memory->bank_count; i++) {
    uint64_t start = memory->banks[i].address, size = memory->banks[i].size;
    if (!size || ((start | size) & (MMU_BLOCK_SIZE - 1U)) ||
        start >= RAM_LIMIT || size > RAM_LIMIT - start ||
        size > UINT64_MAX - total)
      return false;
    uint64_t end = start + size;
    if (start < PERIPHERAL_END && end > PERIPHERAL_START)
      return false;
    for (unsigned int j = 0; j < i; j++) {
      uint64_t other = memory->banks[j].address;
      if (start < other + memory->banks[j].size && other < end)
        return false;
    }
    total += size;
  }
  return true;
}

static mmu_mapping_attrs_t ram_attrs(void) {
  return (mmu_mapping_attrs_t){
    .attr_index = MMU_ATTR_NORMAL_WB, .ap = 0, .shareability = 3,
    .access_flag = true, .pxn = true, .uxn = true
  };
}

static mmu_mapping_attrs_t page_attrs(vaddr_t address,
    const kernel_layout_t *layout) {
  mmu_mapping_attrs_t attrs = ram_attrs();
  if (in_range(address,layout->text)) { attrs.ap=2; attrs.pxn=false; }
  else if (in_range(address,layout->rodata) ||
           in_range(address,layout->el0_text) ||
           (address >= layout->kernel.start && address < layout->text.start))
    attrs.ap=2;
  return attrs;
}

bool kernel_upper_build(mmu_address_space_t *space,
    const mmu_table_ref_t tables[KERNEL_UPPER_TABLES],
    const physmem_map_t *memory, const kernel_layout_t *layout) {
  if (!space || !tables || !layout_valid(layout) ||
      !memory_valid(memory) ||
      !ram_contains(memory, layout->kernel.start,
                    layout->kernel.end - layout->kernel.start))
    return false;
  unsigned int count = KERNEL_UPPER_TABLES;
  for (unsigned int i = 0; i < count; i++) {
    unsigned int expected_level = i == 0U ? 1U :
        (i == 10U) ? 3U : 2U;
    if (tables[i].level != expected_level ||
        !ram_contains(memory, tables[i].physical, MMU_PAGE_SIZE))
      return false;
  }
  mmu_geometry_t geometry = MMU_GEOMETRY_TTBR1_4K_39BIT;
  const vaddr_t base = MMU_TTBR1_BASE;
  if (!mmu_space_init(space, geometry, tables,
                      count, tables[0].physical))
    return false;
  // Preserve links to all eight RAM regions, including empty L2 tables.
  for (unsigned int region = 0; region < KERNEL_RAM_REGIONS; region++) {
    if (!mmu_space_link_table(space, base + ((uint64_t)region << 30), 1,
                             tables[region + 1U].physical))
      return false;
  }
  if (!mmu_space_link_table(space, base + PCIE_START, 1, tables[9].physical) ||
      !mmu_space_link_table(space, base, 2, tables[10].physical))
    return false;

  mmu_mapping_attrs_t normal = ram_attrs();
  for (unsigned int i = 0; i < memory->bank_count; i++) {
    uint64_t start = memory->banks[i].address, size = memory->banks[i].size;
    if (start == 0) { // The first block is supplied as protected L3 pages.
      start += MMU_BLOCK_SIZE;
      size -= MMU_BLOCK_SIZE;
    }
    if (size && !mmu_space_map(space, base + start, start, size,
                                MMU_DESC_BLOCK, normal))
      return false;
  }
  for (vaddr_t address = 0; address < MMU_BLOCK_SIZE;
       address += MMU_PAGE_SIZE) {
    mmu_mapping_attrs_t attrs = page_attrs(address, layout);
    if (!mmu_space_map(space, base + address, address, MMU_PAGE_SIZE,
                        MMU_DESC_PAGE, attrs))
      return false;
  }
  mmu_mapping_attrs_t device = normal;
  device.attr_index = MMU_ATTR_DEVICE;
  device.shareability = 0;
  if (!mmu_space_map(space, base + PERIPHERAL_START, PERIPHERAL_START,
                     PERIPHERAL_END - PERIPHERAL_START,
                     MMU_DESC_BLOCK, device) ||
      !mmu_space_map(space, base + PCIE_START, PCIE_START,
                     PCIE_END - PCIE_START,
                     MMU_DESC_BLOCK, device))
    return false;
  if (!mmu_space_seal(space))
    return false;
  return true;
}

bool kernel_user_build(mmu_address_space_t *space,
    const mmu_table_ref_t tables[KERNEL_USER_TABLES],
    const kernel_layout_t *layout, unsigned int id) {
  if (!tables || !layout_valid(layout) || id > 1 ||
      !mmu_space_init(space, MMU_GEOMETRY_4K_36BIT, tables, KERNEL_USER_TABLES,
                      tables[0].physical))
    return false;
  mmu_mapping_attrs_t code = ram_attrs(), stack = code;
  code.ap = 3; code.uxn = false;
  stack.ap = 1;
  if (!(mmu_space_link_table(space, 0, 1, tables[1].physical) &&
      mmu_space_link_table(space, 0, 2, tables[2].physical) &&
      mmu_space_link_table(space, EL0_STACK_VA, 1, tables[3].physical) &&
      mmu_space_link_table(space, EL0_STACK_VA, 2, tables[4].physical) &&
      mmu_space_map(space, layout->el0_text.start, layout->el0_text.start,
                    MMU_PAGE_SIZE, MMU_DESC_PAGE, code) &&
      mmu_space_map(space, EL0_STACK_VA, layout->el0_stack[id].start,
                    MMU_PAGE_SIZE, MMU_DESC_PAGE, stack)))
    return false;
  mmu_mapping_attrs_t constants = code;
  constants.uxn = true;
  return mmu_space_map(space, EL0_APP_TEXT_VA, layout->app_text.start,
      layout->app_text.end - layout->app_text.start, MMU_DESC_PAGE, code) &&
      mmu_space_map(space, EL0_APP_RODATA_VA, layout->app_constants.start,
      layout->app_constants.end - layout->app_constants.start,
      MMU_DESC_PAGE, constants) &&
      mmu_space_map(space, EL0_APP_DATA_VA, layout->app_data[id].start,
      MMU_PAGE_SIZE, MMU_DESC_PAGE, stack) && mmu_space_seal(space);
}
// Exact lower policy: no privileged identity map, extra leaves or aliases.
bool kernel_user_valid(const mmu_address_space_t *s,
    const kernel_layout_t *layout, unsigned int id) {
  if (!s || !layout_valid(layout) || id > 1 ||
      s->table_count != KERNEL_USER_TABLES || !s->tables ||
      s->geometry.region != MMU_REGION_TTBR0 ||
      s->geometry.va_bits != 36 || s->geometry.pa_bits != 36 ||
      s->geometry.granule_shift != 12 || s->geometry.start_level != 1 ||
      s->root_physical != s->tables[0].physical ||
      s->mair != MMU_MAIR_DEVICE_NC_WB || s->tcr != MMU_TCR_4K_36BIT ||
      (s->state != MMU_SPACE_SEALED && s->state != MMU_SPACE_ACTIVE))
    return false;
  for (unsigned int t = 0; t < KERNEL_USER_TABLES; t++) {
    if (s->tables[t].level != (t == 0 ? 1U : t == 2 || t == 4 ? 3U : 2U) ||
        !s->tables[t].entries || ((uintptr_t)s->tables[t].entries & 4095) ||
        (s->tables[t].physical & 4095) ||
        s->tables[t].physical < layout->bss.start ||
        s->tables[t].physical > layout->bss.end - 4096) return false;
    for (unsigned int j=0;j<t;j++)
      if (s->tables[t].physical == s->tables[j].physical ||
          s->tables[t].entries == s->tables[j].entries) return false;
    for (unsigned int i = 0; i < 512; i++) {
      uint64_t expected = 0;
      if (t == 0 && i == 0) expected = s->tables[1].physical | 3;
      if (t == 0 && i == EL0_STACK_VA / MMU_L1_SIZE)
        expected = s->tables[3].physical | 3;
      if (t == 1 && i == 0) expected = s->tables[2].physical | 3;
      if (t == 3 && i == 0) expected = s->tables[4].physical | 3;
      mmu_mapping_attrs_t attrs = ram_attrs();
      if (t == 2 && i == layout->el0_text.start / MMU_PAGE_SIZE) {
        attrs.ap = 3; attrs.uxn = false;
        if (!mmu_leaf_descriptor(layout->el0_text.start, MMU_DESC_PAGE,
                                  attrs, &expected)) return false;
      }
      if (t == 4 && i == 0) {
        attrs.ap = 1;
        if (!mmu_leaf_descriptor(layout->el0_stack[id].start, MMU_DESC_PAGE,
                                  attrs, &expected)) return false;
      }
      if (t == 4) {
        vaddr_t va = EL0_STACK_VA + (uint64_t)i * MMU_PAGE_SIZE;
        paddr_t pa = 0;
        if (va >= application_image.text.start &&
            va < application_image.text.mapping_end) {
          attrs.ap = 3; attrs.uxn = false;
          pa = layout->app_text.start + va - application_image.text.start;
        } else if (va >= application_image.constants.start &&
                   va < application_image.constants.mapping_end) {
          attrs.ap = 3;
          pa = layout->app_constants.start +
              va - application_image.constants.start;
        } else if (va == EL0_APP_DATA_VA) {
          attrs.ap = 1; pa = layout->app_data[id].start;
        }
        if (pa && !mmu_leaf_descriptor(pa, MMU_DESC_PAGE, attrs, &expected))
          return false;
      }
      if (s->tables[t].entries[i] != expected) return false;
    }
  }
  return true;
}

bool kernel_upper_valid(const mmu_address_space_t *s,
    const physmem_map_t *memory, const kernel_layout_t *layout) {
  if (!s || !layout_valid(layout) || !memory_valid(memory) ||
      !ram_contains(memory,layout->kernel.start,
                    layout->kernel.end-layout->kernel.start) ||
      s->table_count != KERNEL_UPPER_TABLES || !s->tables ||
      s->geometry.region != MMU_REGION_TTBR1 || s->geometry.va_bits != 39 ||
      s->geometry.pa_bits != 36 || s->geometry.granule_shift != 12 ||
      s->geometry.start_level != 1 || s->mair != MMU_MAIR_DEVICE_NC_WB ||
      s->tcr != MMU_TCR_DUAL_4K ||
      (s->state != MMU_SPACE_ACTIVE && s->state != MMU_SPACE_SEALED) ||
      s->root_physical != s->tables[0].physical) return false;
  for (unsigned int t = 0; t < KERNEL_UPPER_TABLES; t++) {
    const mmu_table_ref_t *r = &s->tables[t];
    if (!r->entries || ((uintptr_t)r->entries & 4095) ||
        r->level != (t == 0 ? 1U : t == 10 ? 3U : 2U) ||
        (r->physical & 4095) || r->physical < layout->bss.start ||
        r->physical > layout->bss.end - 4096) return false;
    for (unsigned int j = 0; j < t; j++)
      if (r->physical == s->tables[j].physical ||
          r->entries == s->tables[j].entries) return false;
    for (unsigned int i = 0; i < 512; i++) {
      uint64_t expected = 0;
      mmu_mapping_attrs_t a = ram_attrs();
      paddr_t pa = 0;
      bool leaf = false;
      if (t == 0) {
        unsigned int child = i < 8 ? i+1 : i == 24 ? 9 : 0;
        expected = child ? s->tables[child].physical | 3 : 0;
      } else if (t == 1 && !i) expected = s->tables[10].physical | 3;
      else if (t < 9) {
        pa = ((uint64_t)(t-1) << 30) + (uint64_t)i * MMU_BLOCK_SIZE;
        leaf = ram_contains(memory, pa, MMU_BLOCK_SIZE);
        if (pa >= PERIPHERAL_START && pa < PERIPHERAL_END) {
          leaf = true; a.attr_index = MMU_ATTR_DEVICE; a.shareability = 0;
        }
      } else if (t == 9 && i < 32) {
        pa = PCIE_START + (uint64_t)i*MMU_BLOCK_SIZE;
        a.attr_index = MMU_ATTR_DEVICE; a.shareability = 0; leaf = true;
      } else if (t == 10) {
        pa = (uint64_t)i*MMU_PAGE_SIZE;
        a = page_attrs(pa, layout);
        leaf = true;
      }
      if (leaf && !mmu_leaf_descriptor(pa, t == 10 ? MMU_DESC_PAGE :
                                       MMU_DESC_BLOCK, a, &expected))
        return false;
      if (r->entries[i] != expected) return false;
    }
  }
  return true;
}
bool kernel_idle_valid(const mmu_address_space_t *s) {
  if (!s || !s->tables || s->table_count != 1 ||
      s->geometry.region != MMU_REGION_TTBR0 || s->geometry.va_bits != 36 ||
      s->geometry.pa_bits != 36 || s->geometry.start_level != 1 ||
      s->geometry.granule_shift != 12 || s->mair != MMU_MAIR_DEVICE_NC_WB ||
      s->tcr != MMU_TCR_4K_36BIT ||
      s->root_physical != s->tables[0].physical ||
      s->tables[0].level != 1 || !s->tables[0].entries ||
      ((uintptr_t)s->tables[0].entries & 4095) || (s->root_physical & 4095) ||
      (s->state != MMU_SPACE_SEALED && s->state != MMU_SPACE_ACTIVE))
    return false;
  for (unsigned int i=0;i<512;i++) if (s->tables[0].entries[i]) return false;
  return true;
}
