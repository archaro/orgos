#include "kernel_map.h"
#include "development_config.h"
#include "application_image.h"
#include "kernel_address.h"

#define RAM_LIMIT (8ULL << 30)
#define PERIPHERAL_START 0xfc000000ULL
#define PERIPHERAL_END 0x100000000ULL
#define PCIE_START 0x600000000ULL
#define PCIE_END 0x604000000ULL

_Static_assert(MMU_BLOCK_SIZE == KERNEL_IMAGE_BLOCK_SIZE &&
    MMU_PAGE_SIZE == KERNEL_IMAGE_PAGE_SIZE &&
    MMU_TABLE_ENTRIES * sizeof(uint64_t) == KERNEL_IMAGE_PAGE_SIZE &&
    KERNEL_UPPER_BASE_TABLES == KERNEL_RAM_REGIONS + 2 &&
    KERNEL_IMAGE_LIMIT > 0 && KERNEL_IMAGE_LIMIT % MMU_BLOCK_SIZE == 0 &&
    KERNEL_IMAGE_LIMIT < MMU_L1_SIZE, "Protected image geometry");

_Static_assert((EL0_STACK_VA & (MMU_L1_SIZE - 1U)) == 0,
               "Diagnostic stack starts a fresh L1 region");
_Static_assert(EL0_STACK_VA >= RAM_LIMIT &&
               EL0_STACK_TOP <= (1ULL << MMU_VA_BITS) &&
               (EL0_STACK_VA >= PCIE_END || EL0_STACK_TOP <= PCIE_START),
               "Diagnostic stack must be outside RAM and Device windows");
_Static_assert(EL0_STACK_TOP == EL0_STACK_VA + MMU_PAGE_SIZE,
               "Diagnostic stack is exactly one page");
_Static_assert(EL0_APP_PAGE_SIZE == MMU_PAGE_SIZE &&
               EL0_APP_DATA_PAGES > 0 &&
               EL0_APP_DATA_BYTES == EL0_APP_DATA_PAGES * MMU_PAGE_SIZE &&
               ((EL0_APP_TEXT_VA | EL0_APP_TEXT_TOP | EL0_APP_RODATA_VA |
                 EL0_APP_RODATA_TOP | EL0_APP_DATA_VA | EL0_APP_DATA_TOP) &
                (MMU_PAGE_SIZE - 1U)) == 0 &&
               EL0_STACK_GUARD_VA + MMU_PAGE_SIZE == EL0_STACK_VA &&
               EL0_STACK_TOP <= EL0_APP_TEXT_VA &&
               EL0_APP_TEXT_VA < EL0_APP_TEXT_TOP &&
               EL0_APP_TEXT_TOP <= EL0_APP_RODATA_VA &&
               EL0_APP_RODATA_VA < EL0_APP_RODATA_TOP &&
               EL0_APP_RODATA_TOP <= EL0_APP_DATA_VA &&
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
      layout->text.start < 0x81000U ||
      layout->kernel.start > layout->text.start ||
      layout->kernel.end != layout->app_data[1].end ||
      !kernel_image_blocks(layout->kernel.end))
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
      layout->app_data[0].end - layout->app_data[0].start ==
          EL0_APP_DATA_BYTES &&
      layout->app_data[1].end - layout->app_data[1].start ==
          EL0_APP_DATA_BYTES &&
      layout->el0_text.end - layout->el0_text.start == MMU_PAGE_SIZE &&
      layout->el0_stack[0].end - layout->el0_stack[0].start == MMU_PAGE_SIZE &&
      layout->el0_stack[1].end - layout->el0_stack[1].start == MMU_PAGE_SIZE;
}

static bool in_range(vaddr_t address, kernel_range_t range) {
  return address >= range.start && address < range.end;
}

static bool ram_contains(const physmem_map_t *memory, paddr_t start,
    uint64_t size) {
  // Walk the union without sorting or mutating the firmware inventory.
  // Adjacent banks can jointly cover an extent; holes never can.
  if (!size || size > UINT64_MAX - start) return false;
  uint64_t end = start + size, cursor = start;
  for (unsigned int step = 0; step < memory->bank_count; step++) {
    uint64_t next = cursor;
    for (unsigned int i = 0; i < memory->bank_count; i++) {
      uint64_t base = memory->banks[i].address;
      uint64_t limit = base + memory->banks[i].size;
      if (base <= cursor && limit > next) next = limit;
    }
    if (next >= end) return true;
    if (next == cursor) return false;
    cursor = next;
  }
  return false;
}

bool kernel_ram_valid(const physmem_map_t *memory) {
  if (!memory || !memory->bank_count ||
      memory->bank_count > FDT_MAX_MEMORY_BANKS)
    return false;
  uint64_t total = 0;
  for (unsigned int i = 0; i < memory->bank_count; i++) {
    uint64_t start = memory->banks[i].address, size = memory->banks[i].size;
    if (!size || ((start | size) & (MMU_PAGE_SIZE - 1U)) ||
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

// The protected prefix is always first. Each bank contributes at most two
// boundary blocks; duplicate/shared blocks and fully covered unions need
// no additional table. This bound is independent of total RAM size.
typedef struct {
  paddr_t blocks[KERNEL_IMAGE_L3_CAPACITY + KERNEL_RAM_L3_CAPACITY];
  unsigned int count;
} upper_l3_plan_t;

static bool l3_plan(const physmem_map_t *memory, paddr_t image_end,
    upper_l3_plan_t *plan) {
  unsigned int protected = kernel_image_blocks(image_end);
  if (!protected || !kernel_ram_valid(memory)) return false;
  *plan = (upper_l3_plan_t){0};
  for (unsigned int i = 0; i < protected; i++)
    plan->blocks[plan->count++] = i * MMU_BLOCK_SIZE;
  for (unsigned int i = 0; i < memory->bank_count; i++) {
    paddr_t start = memory->banks[i].address;
    paddr_t end = start + memory->banks[i].size;
    paddr_t candidates[] = {start & ~(MMU_BLOCK_SIZE - 1U),
                           (end - 1U) & ~(MMU_BLOCK_SIZE - 1U)};
    for (unsigned int j = 0; j < 2; j++) {
      paddr_t block = candidates[j];
      if (ram_contains(memory, block, MMU_BLOCK_SIZE)) continue;
      bool found = false;
      for (unsigned int k = 0; k < plan->count; k++)
        if (plan->blocks[k] == block) found = true;
      if (found) continue;
      if (plan->count == sizeof(plan->blocks) / sizeof(plan->blocks[0]))
        return false;
      plan->blocks[plan->count++] = block;
    }
  }
  return true;
}

unsigned int kernel_upper_table_count(const physmem_map_t *memory,
    paddr_t image_end) {
  upper_l3_plan_t plan;
  return l3_plan(memory, image_end, &plan) ?
      KERNEL_UPPER_BASE_TABLES + plan.count : 0;
}

static int l3_index(const upper_l3_plan_t *plan, paddr_t block) {
  for (unsigned int i = 0; i < plan->count; i++)
    if (plan->blocks[i] == block) return KERNEL_UPPER_BASE_TABLES + i;
  return -1;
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

static bool table_backing_valid(const mmu_table_ref_t *ref,
    const kernel_layout_t *layout) {
  paddr_t pa;
  return ref->entries && !((uintptr_t)ref->entries & (MMU_PAGE_SIZE - 1)) &&
      !(ref->physical & (MMU_PAGE_SIZE - 1)) &&
      ref->physical >= layout->bss.start &&
      ref->physical <= layout->bss.end - MMU_PAGE_SIZE &&
      kernel_pointer_physical(ref->entries, MMU_PAGE_SIZE, &pa) &&
      pa == ref->physical;
}

bool kernel_upper_build(mmu_address_space_t *space,
    const mmu_table_ref_t *tables, size_t count,
    const physmem_map_t *memory, const kernel_layout_t *layout) {
  if (!space || !tables || !layout_valid(layout) ||
      !kernel_ram_valid(memory) ||
      !ram_contains(memory, layout->kernel.start,
                    layout->kernel.end - layout->kernel.start))
    return false;
  upper_l3_plan_t plan;
  if (!l3_plan(memory, layout->kernel.end, &plan) ||
      count != KERNEL_UPPER_BASE_TABLES + plan.count)
    return false;
  for (unsigned int i = 0; i < count; i++) {
    unsigned int expected_level = i == 0U ? 1U :
        (i >= KERNEL_UPPER_BASE_TABLES) ? 3U : 2U;
    if (tables[i].level != expected_level ||
        !table_backing_valid(&tables[i], layout) ||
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
  if (!mmu_space_link_table(space, base + PCIE_START, 1, tables[9].physical))
    return false;
  for (unsigned int i = 0; i < plan.count; i++)
    if (!mmu_space_link_table(space, base + plan.blocks[i], 2,
            tables[KERNEL_UPPER_BASE_TABLES + i].physical))
      return false;

  mmu_mapping_attrs_t normal = ram_attrs();
  for (paddr_t block = 0; block < RAM_LIMIT; block += MMU_BLOCK_SIZE) {
    if (l3_index(&plan, block) >= 0) continue;
    if (ram_contains(memory, block, MMU_BLOCK_SIZE) &&
        !mmu_space_map(space, base + block, block, MMU_BLOCK_SIZE,
                       MMU_DESC_BLOCK, normal))
      return false;
  }
  for (unsigned int i = 0; i < plan.count; i++) {
    for (unsigned int page = 0; page < MMU_TABLE_ENTRIES; page++) {
      paddr_t address = plan.blocks[i] + page * MMU_PAGE_SIZE;
      if (ram_contains(memory, address, MMU_PAGE_SIZE) &&
          !mmu_space_map(space, base + address, address, MMU_PAGE_SIZE,
                         MMU_DESC_PAGE, page_attrs(address, layout)))
        return false;
    }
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
  if (!tables || !layout_valid(layout) || id > 1)
    return false;
  for (unsigned int t = 0; t < KERNEL_USER_TABLES; t++)
    if (!table_backing_valid(&tables[t], layout) ||
        tables[t].level != (t == 0 ? 1U : t == 2 || t == 4 ? 3U : 2U))
      return false;
  if (!mmu_space_init(space, MMU_GEOMETRY_4K_36BIT, tables, KERNEL_USER_TABLES,
                      tables[0].physical))
    return false;
  mmu_mapping_attrs_t code = ram_attrs(), stack = code;
  code.ap = 3; code.uxn = false;
  stack.ap = 1;
  if (!(mmu_space_link_table(space, 0, 1, tables[1].physical) &&
      mmu_space_link_table(space, layout->el0_text.start &
          ~(MMU_BLOCK_SIZE - 1U), 2, tables[2].physical) &&
      mmu_space_link_table(space, EL0_STACK_VA, 1, tables[3].physical) &&
      mmu_space_link_table(space, EL0_STACK_VA, 2, tables[4].physical) &&
#if ORGOS_DEVELOPMENT
      mmu_space_map(space, layout->el0_text.start, layout->el0_text.start,
                    MMU_PAGE_SIZE, MMU_DESC_PAGE, code) &&
#endif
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
      EL0_APP_DATA_BYTES, MMU_DESC_PAGE, stack) && mmu_space_seal(space);
}
static bool zero_entries(const uint64_t *entries,unsigned int first,
    unsigned int end) {
  unsigned int i=first;
  for (;end-i>=4;i+=4)
    if (entries[i]|entries[i+1]|entries[i+2]|entries[i+3]) return false;
  for (;i<end;i++) if (entries[i]) return false;
  return true;
}
static bool single_entry(const uint64_t *entries,unsigned int index,
    uint64_t expected) {
  return entries[index]==expected && zero_entries(entries,0,index) &&
      zero_entries(entries,index+1,MMU_TABLE_ENTRIES);
}
static bool page_entries(const uint64_t *entries,unsigned int first,
    unsigned int end,paddr_t physical,uint64_t attrs) {
  for (unsigned int i=first;i<end;i++,physical+=MMU_PAGE_SIZE)
    if (entries[i]!=(physical|attrs)) return false;
  return true;
}

// Exact lower policy: every descriptor is compared, including all holes.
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
  for (unsigned int t=0;t<KERNEL_USER_TABLES;t++) {
    if (s->tables[t].level!=(t==0 ? 1U : t==2 || t==4 ? 3U : 2U) ||
        !table_backing_valid(&s->tables[t],layout)) return false;
    for (unsigned int j=0;j<t;j++)
      if (s->tables[t].physical==s->tables[j].physical ||
          s->tables[t].entries==s->tables[j].entries) return false;
  }
  mmu_mapping_attrs_t code=ram_attrs(),constant=code,data=code;
  code.ap=3;code.uxn=false;constant.ap=3;data.ap=1;
  uint64_t code_page,constant_page,data_page;
  // layout_valid proves page alignment and the <=16 MiB physical bounds.
  if (!mmu_leaf_descriptor(0,MMU_DESC_PAGE,code,&code_page) ||
      !mmu_leaf_descriptor(0,MMU_DESC_PAGE,constant,&constant_page) ||
      !mmu_leaf_descriptor(0,MMU_DESC_PAGE,data,&data_page)) return false;
  const uint64_t *root=s->tables[0].entries;
  unsigned int stack_l1=EL0_STACK_VA/MMU_L1_SIZE;
  if (root[0]!=(s->tables[1].physical|3) ||
      root[stack_l1]!=(s->tables[3].physical|3) ||
      !zero_entries(root,1,stack_l1) ||
      !zero_entries(root,stack_l1+1,MMU_TABLE_ENTRIES) ||
      !single_entry(s->tables[1].entries,layout->el0_text.start/MMU_BLOCK_SIZE,
        s->tables[2].physical|3) ||
      !single_entry(s->tables[3].entries,0,s->tables[4].physical|3) ||
      !single_entry(s->tables[2].entries,
        layout->el0_text.start/MMU_PAGE_SIZE%MMU_TABLE_ENTRIES,
        ORGOS_DEVELOPMENT ? layout->el0_text.start|code_page : 0)) return false;
  const uint64_t *page=s->tables[4].entries;
  unsigned int text_first=(EL0_APP_TEXT_VA-EL0_STACK_VA)/MMU_PAGE_SIZE;
  unsigned int text_end=(application_image.text.mapping_end-EL0_STACK_VA)/MMU_PAGE_SIZE;
  unsigned int const_first=(EL0_APP_RODATA_VA-EL0_STACK_VA)/MMU_PAGE_SIZE;
  unsigned int const_end=(application_image.constants.mapping_end-EL0_STACK_VA)/MMU_PAGE_SIZE;
  unsigned int data_first=(EL0_APP_DATA_VA-EL0_STACK_VA)/MMU_PAGE_SIZE;
  unsigned int data_end=(EL0_APP_DATA_TOP-EL0_STACK_VA)/MMU_PAGE_SIZE;
  return page[0]==(layout->el0_stack[id].start|data_page) &&
      zero_entries(page,1,text_first) &&
      page_entries(page,text_first,text_end,layout->app_text.start,code_page) &&
      zero_entries(page,text_end,const_first) &&
      page_entries(page,const_first,const_end,layout->app_constants.start,constant_page) &&
      zero_entries(page,const_end,data_first) &&
      page_entries(page,data_first,data_end,layout->app_data[id].start,data_page) &&
      zero_entries(page,data_end,MMU_TABLE_ENTRIES);
}

// Audit-local sorted union. Rebuilt from validated authoritative RAM on
// every call; this is not a cached validation result or descriptor snapshot.
typedef struct {
  kernel_range_t range[FDT_MAX_MEMORY_BANKS];
  unsigned int count;
} ram_union_t;

static ram_union_t audit_ram_union(const physmem_map_t *memory) {
  ram_union_t u={0};
  for (unsigned int i=0;i<memory->bank_count;i++) {
    kernel_range_t r={memory->banks[i].address,
      memory->banks[i].address+memory->banks[i].size};
    unsigned int j=u.count++;
    while (j && u.range[j-1].start>r.start) {
      u.range[j]=u.range[j-1];j--;
    }
    u.range[j]=r;
  }
  unsigned int count=0;
  for (unsigned int i=0;i<u.count;i++) {
    if (count && u.range[count-1].end==u.range[i].start)
      u.range[count-1].end=u.range[i].end;
    else u.range[count++]=u.range[i];
  }
  u.count=count;
  return u;
}
#define AUDIT_CHUNK 64U
_Static_assert(MMU_TABLE_ENTRIES%AUDIT_CHUNK==0, "Exact audit chunks");

static void expected_span(uint64_t expected[AUDIT_CHUNK],paddr_t first,
    uint64_t stride,paddr_t lo,paddr_t hi,uint64_t attrs) {
  paddr_t end=first+AUDIT_CHUNK*stride;
  if (lo<first) lo=first;
  if (hi>end) hi=end;
  for (paddr_t pa=lo;pa<hi;pa+=stride)
    expected[(pa-first)/stride]=pa|attrs;
}

bool kernel_upper_valid(const mmu_address_space_t *s,
    const physmem_map_t *memory, const kernel_layout_t *layout) {
  upper_l3_plan_t plan;
  if (!s || !layout_valid(layout) ||
      !l3_plan(memory, layout->kernel.end, &plan) ||
      !ram_contains(memory,layout->kernel.start,
                    layout->kernel.end-layout->kernel.start) ||
      s->table_count != KERNEL_UPPER_BASE_TABLES + plan.count || !s->tables ||
      s->geometry.region != MMU_REGION_TTBR1 || s->geometry.va_bits != 39 ||
      s->geometry.pa_bits != 36 || s->geometry.granule_shift != 12 ||
      s->geometry.start_level != 1 || s->mair != MMU_MAIR_DEVICE_NC_WB ||
      s->tcr != MMU_TCR_DUAL_4K ||
      (s->state != MMU_SPACE_ACTIVE && s->state != MMU_SPACE_SEALED) ||
      s->root_physical != s->tables[0].physical) return false;
  ram_union_t ram=audit_ram_union(memory);
  unsigned int protected=kernel_image_blocks(layout->kernel.end);
  // Encode attributes once per audit, still using the checked backend.
  // Validated RAM/layout geometry bounds and aligns every expected PA;
  // physical address bits cannot overlap these attribute/type bits.
  _Static_assert(RAM_LIMIT <= (1ULL << MMU_PA_BITS) &&
      PCIE_END <= (1ULL << MMU_PA_BITS), "Audit physical address bounds");
  uint64_t normal_block,normal_page,text_page,ro_page,device_block;
  mmu_mapping_attrs_t normal=ram_attrs(),text=normal,ro=normal,device=normal;
  text.ap=2;text.pxn=false;ro.ap=2;
  device.attr_index=MMU_ATTR_DEVICE;device.shareability=0;
  if (!mmu_leaf_descriptor(0,MMU_DESC_BLOCK,normal,&normal_block) ||
      !mmu_leaf_descriptor(0,MMU_DESC_PAGE,normal,&normal_page) ||
      !mmu_leaf_descriptor(0,MMU_DESC_PAGE,text,&text_page) ||
      !mmu_leaf_descriptor(0,MMU_DESC_PAGE,ro,&ro_page) ||
      !mmu_leaf_descriptor(0,MMU_DESC_BLOCK,device,&device_block)) return false;
  for (unsigned int t = 0; t < s->table_count; t++) {
    const mmu_table_ref_t *r = &s->tables[t];
    if (!table_backing_valid(r, layout) ||
        r->level != (t == 0 ? 1U : t >= KERNEL_UPPER_BASE_TABLES ? 3U : 2U))
      return false;
    for (unsigned int j = 0; j < t; j++)
      if (r->physical == s->tables[j].physical ||
          r->entries == s->tables[j].entries) return false;
    // A small call-local scratch chunk keeps the exact full comparison
    // linear without repeated bank/attribute decoding for each descriptor.
    for (unsigned int start=0;start<MMU_TABLE_ENTRIES;start+=AUDIT_CHUNK) {
      uint64_t expected[AUDIT_CHUNK];
      // Word stores avoid the freestanding byte-wise memset used for an
      // aggregate initializer. Volatile applies only to local scratch and
      // prevents the compiler from recreating that library call.
      volatile uint64_t *clear=expected;
      for (unsigned int i=0;i<AUDIT_CHUNK;i+=4) {
        clear[i]=0;clear[i+1]=0;clear[i+2]=0;clear[i+3]=0;
      }
      if (t==0) {
        if (start==0) {
          for (unsigned int i=0;i<KERNEL_RAM_REGIONS;i++)
            expected[i]=s->tables[i+1].physical|3;
          expected[24]=s->tables[9].physical|3;
        }
      } else if (t<9) {
        paddr_t first=((uint64_t)(t-1)<<30)+start*MMU_BLOCK_SIZE;
        paddr_t end=first+AUDIT_CHUNK*MMU_BLOCK_SIZE;
        for (unsigned int bank=0;bank<ram.count;bank++) {
          paddr_t lo=(ram.range[bank].start+MMU_BLOCK_SIZE-1)&~(MMU_BLOCK_SIZE-1);
          paddr_t hi=ram.range[bank].end&~(MMU_BLOCK_SIZE-1);
          expected_span(expected,first,MMU_BLOCK_SIZE,lo,hi,normal_block);
          // Partial blocks are derived independently from RAM boundaries.
          // Merged adjacent banks have no artificial internal boundary.
          paddr_t boundary[]={ram.range[bank].start,ram.range[bank].end};
          for (unsigned int j=0;j<2;j++) {
            if (!(boundary[j]&(MMU_BLOCK_SIZE-1))) continue;
            paddr_t block=boundary[j]&~(MMU_BLOCK_SIZE-1);
            if (block<first || block>=end) continue;
            int child=l3_index(&plan,block);
            if (child<0) return false;
            expected[(block-first)/MMU_BLOCK_SIZE]=s->tables[child].physical|3;
          }
        }
        for (unsigned int i=0;i<protected;i++) {
          paddr_t block=i*MMU_BLOCK_SIZE;
          if (block>=first && block<end)
            expected[(block-first)/MMU_BLOCK_SIZE]=
                s->tables[KERNEL_UPPER_BASE_TABLES+i].physical|3;
        }
        expected_span(expected,first,MMU_BLOCK_SIZE,
            PERIPHERAL_START,PERIPHERAL_END,device_block);
      } else if (t==9) {
        paddr_t first=PCIE_START+start*MMU_BLOCK_SIZE;
        expected_span(expected,first,MMU_BLOCK_SIZE,
            PCIE_START,PCIE_END,device_block);
      } else {
        paddr_t first=plan.blocks[t-KERNEL_UPPER_BASE_TABLES]+start*MMU_PAGE_SIZE;
        for (unsigned int bank=0;bank<ram.count;bank++)
          expected_span(expected,first,MMU_PAGE_SIZE,
              ram.range[bank].start,ram.range[bank].end,normal_page);
        // All section pages lie inside the already-validated RAM-covered
        // kernel extent. Overlay only their original section permissions.
        expected_span(expected,first,MMU_PAGE_SIZE,
            layout->kernel.start,layout->text.start,ro_page);
        expected_span(expected,first,MMU_PAGE_SIZE,
            layout->rodata.start,layout->rodata.end,ro_page);
        expected_span(expected,first,MMU_PAGE_SIZE,
            layout->el0_text.start,layout->el0_text.end,ro_page);
        expected_span(expected,first,MMU_PAGE_SIZE,
            layout->text.start,layout->text.end,text_page);
      }
      for (unsigned int i=0;i<AUDIT_CHUNK;i+=4)
        if ((r->entries[start+i]^expected[i]) |
            (r->entries[start+i+1]^expected[i+1]) |
            (r->entries[start+i+2]^expected[i+2]) |
            (r->entries[start+i+3]^expected[i+3])) return false;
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
  return zero_entries(s->tables[0].entries,0,MMU_TABLE_ENTRIES);
}
