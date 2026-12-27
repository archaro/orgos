#include "process_limits.h"
// Fixed final-map/allocator procedure, with modeled CPU-pointer/PA binding.
#define main capacity_regression_main
#define kernel_pointer_physical capacity_pointer_physical
#include "application_capacity_test.c"
#undef kernel_pointer_physical
#undef main
#include "page.h"

static uint64_t upper_pages[KERNEL_UPPER_TABLE_CAPACITY][512]
    __attribute__((aligned(4096)));
static mmu_table_ref_t upper_refs[KERNEL_UPPER_TABLE_CAPACITY];
static mmu_address_space_t upper;

bool kernel_pointer_physical(const void *p, size_t n, paddr_t *pa) {
  return address(p, n, upper_pages, sizeof(upper_pages), 0x220000, pa) ||
      capacity_pointer_physical(p, n, pa);
}

static physmem_map_t memory(const fdt_memory_range_t *banks, unsigned int n) {
  physmem_map_t m = {.bank_count = n};
  memcpy(m.banks, banks, n * sizeof(*banks));
  for (unsigned int i = 0; i < n; i++)
    m.described_ram_bytes += banks[i].size;
  m.reservations[0] = (physmem_reservation_t){layout.kernel.start,
      layout.kernel.end - layout.kernel.start, PHYSMEM_RESERVED_KERNEL};
  m.reservations[1] = (physmem_reservation_t){0, 4096,
      PHYSMEM_RESERVED_LOW_PAGE};
  // A partial firmware reservation must exclude the entire touched page.
  m.reservations[2] = (physmem_reservation_t){0x600001, 1,
      PHYSMEM_RESERVED_FDT_NODE};
  m.reservation_count = 3;
  return m;
}

static bool described(const physmem_map_t *m, paddr_t pa) {
  for (unsigned int i = 0; i < m->bank_count; i++)
    if (pa >= m->banks[i].address &&
        pa - m->banks[i].address < m->banks[i].size) return true;
  return false;
}

static mmu_descriptor_info_t inspect(paddr_t pa) {
  mmu_descriptor_info_t i;
  assert(mmu_space_inspect(&upper, MMU_TTBR1_BASE + pa, &i));
  return i;
}

static void mapped_ram(paddr_t pa, mmu_descriptor_kind_t kind) {
  mmu_descriptor_info_t i = inspect(pa);
  assert(i.kind == kind && i.physical_address == pa &&
      i.attr_index == MMU_ATTR_NORMAL_WB && i.access_permissions == 0 &&
      i.pxn && i.uxn && ((i.leaf_descriptor >> 8) & 3) == 3 && i.access_flag);
}

static void build(const physmem_map_t *m) {
  unsigned int count = kernel_upper_table_count(m, layout.kernel.end);
  assert(count && count <= KERNEL_UPPER_TABLE_CAPACITY);
  for (unsigned int t = 0; t < KERNEL_UPPER_TABLE_CAPACITY; t++) {
    memset(upper_pages[t], 0xa5, sizeof(upper_pages[t]));
    upper_refs[t] = (mmu_table_ref_t){upper_pages[t], 0x220000 + t * 4096,
        t == 0 ? 1 : t < KERNEL_UPPER_BASE_TABLES ? 2 : 3};
  }
  upper = (mmu_address_space_t){0};
  // Capacity rejection occurs before any descriptor is cleared or space sealed.
  assert(!kernel_upper_build(&upper, upper_refs, count - 1, m, &layout));
  assert(upper.state == MMU_SPACE_EMPTY &&
      upper_pages[0][0] == UINT64_C(0xa5a5a5a5a5a5a5a5));
  mmu_table_ref_t saved = upper_refs[11];
  upper_refs[11] = upper_refs[10];
  assert(!kernel_upper_build(&upper, upper_refs, count, m, &layout));
  assert(upper.state == MMU_SPACE_EMPTY &&
      upper_pages[0][0] == UINT64_C(0xa5a5a5a5a5a5a5a5));
  upper_refs[11] = saved;
  assert(kernel_upper_build(&upper, upper_refs, count, m, &layout));
  assert(kernel_upper_valid(&upper, m, &layout));
  // Capacity is not registration: unused storage was never touched or linked.
  for (unsigned int t = count; t < KERNEL_UPPER_TABLE_CAPACITY; t++)
    for (unsigned int p = 0; p < 512; p++)
      assert(upper_pages[t][p] == UINT64_C(0xa5a5a5a5a5a5a5a5));
  if (mapping_borrows[0].space) {
    assert(kernel_user_valid(mapping_space(0)));
    assert(kernel_user_valid(mapping_space(1)));
  }
  assert(inspect(layout.text.start).access_permissions == 2 &&
      !inspect(layout.text.start).pxn && inspect(layout.text.start).uxn);
  assert(inspect(layout.rodata.start).access_permissions == 2 &&
      inspect(layout.rodata.start).pxn);
  assert(inspect(0xfc000000).attr_index == MMU_ATTR_DEVICE);
  assert(inspect(0x600000000ULL).attr_index == MMU_ATTR_DEVICE);
  // Corrupt protected image permissions independently of RAM-boundary tests.
  unsigned int text_page = layout.text.start / MMU_PAGE_SIZE % 512;
  uint64_t text = upper_pages[KERNEL_UPPER_BASE_TABLES][text_page];
  upper_pages[KERNEL_UPPER_BASE_TABLES][text_page] = text ^ (1ULL << 7);
  assert(!kernel_upper_valid(&upper, m, &layout));
  upper_pages[KERNEL_UPPER_BASE_TABLES][text_page] = text;
  assert(kernel_upper_valid(&upper, m, &layout));
}

static void audit_corruption(const physmem_map_t *m, paddr_t hole,
    paddr_t mapped) {
  mmu_descriptor_info_t a = inspect(hole), b = inspect(mapped);
  assert(a.kind == MMU_DESC_UNMAPPED && b.kind == MMU_DESC_PAGE);
  // Resolve only the test write location; expected validity comes from m.
  unsigned int table = 0;
  while (table < upper.table_count && upper_refs[table].physical !=
      (b.l2_descriptor & UINT64_C(0x0000fffffffff000))) table++;
  assert(table < upper.table_count);
  unsigned int p = hole / MMU_PAGE_SIZE % 512;
  uint64_t old = upper_pages[table][p];
  assert(mmu_leaf_descriptor(hole, MMU_DESC_PAGE,
      (mmu_mapping_attrs_t){MMU_ATTR_NORMAL_WB, 0, 3, true, true, true},
      &upper_pages[table][p]));
  assert(!kernel_upper_valid(&upper, m, &layout));
  upper_pages[table][p] = old;
  p = mapped / MMU_PAGE_SIZE % 512;old = upper_pages[table][p];
  const uint64_t corrupt[] = {0, old ^ (1ULL << 53), old ^ (1ULL << 6),
      old ^ (1ULL << 2), old + MMU_PAGE_SIZE};
  for (unsigned int n = 0; n < sizeof(corrupt) / sizeof(corrupt[0]); n++) {
    upper_pages[table][p] = corrupt[n];
    assert(!kernel_upper_valid(&upper, m, &layout));
  }
  upper_pages[table][p] = old;
  assert(kernel_upper_valid(&upper, m, &layout));
}

static void allocator(const physmem_map_t *m) {
  assert(page_init(m));
  page_stats_t stats;assert(page_get_stats(&stats));
  assert(stats.total_pages == m->described_ram_bytes / PAGE_SIZE);
  assert(!page_claim_run(0x600000, 1)); // firmware exclusion
  assert(!page_claim_run(layout.bss.start, 1)); // includes early tables
  for (unsigned int i = 0; i < m->bank_count; i++) {
    paddr_t last = m->banks[i].address + m->banks[i].size - PAGE_SIZE;
    assert(page_claim_run(last, 1));
    mmu_descriptor_info_t leaf = inspect(last);
    assert(leaf.kind != MMU_DESC_UNMAPPED && leaf.physical_address == last);
    assert(page_free_run(last, 1));
  }
  assert(page_get_stats(&stats) && !stats.allocated_pages);
}

static void audit_every_word(const physmem_map_t *m) {
  const unsigned int bits[]={0,7,12,53,54};
  // Every root/link/leaf/hole word participates in the exact comparison.
  for (unsigned int t=0;t<upper.table_count;t++) {
    for (unsigned int i=0;i<MMU_TABLE_ENTRIES;i++) {
      uint64_t old=upper_pages[t][i];
      for (unsigned int b=0;b<sizeof(bits)/sizeof(bits[0]);b++) {
        upper_pages[t][i]=old^(1ULL<<bits[b]);
        assert(!kernel_upper_valid(&upper,m,&layout));
      }
      upper_pages[t][i]=old;
    }
  }
  for (unsigned int id=0;id<MAPPING_WITNESSES;id++) {
    for (unsigned int t=0;t<KERNEL_USER_TABLES;t++) {
      for (unsigned int i=0;i<MMU_TABLE_ENTRIES;i++) {
        uint64_t old=tables[id][t][i];
        for (unsigned int b=0;b<sizeof(bits)/sizeof(bits[0]);b++) {
          tables[id][t][i]=old^(1ULL<<bits[b]);
          assert(!kernel_user_valid(mapping_space(id)));
        }
        tables[id][t][i]=old;
      }
    }
    assert(kernel_user_valid(mapping_space(id)));
  }
  assert(kernel_upper_valid(&upper,m,&layout));
  physmem_map_t changed=*m;
  changed.banks[0].size-=MMU_PAGE_SIZE;
  assert(!kernel_upper_valid(&upper,&changed,&layout));
  kernel_layout_t permissions=layout;
  permissions.text.end-=MMU_PAGE_SIZE;
  assert(!kernel_upper_valid(&upper,m,&permissions));
}

int main(void) {
  assert(!capacity_regression_main()); // actual EL0 protection/admission checks
  mapping_acquire();
  const fdt_memory_range_t reported[] = {
    {0, 0x3b300000}, {0x40000000, 0xbc000000},
    {0x100000000ULL, 0x80000000}, {0x180000000ULL, 0x80000000}
  };
  physmem_map_t m = memory(reported, 4);build(&m);
  audit_every_word(&m);
  assert(upper.table_count == KERNEL_UPPER_BASE_TABLES +
      kernel_image_blocks(layout.kernel.end) + 1);
  mapped_ram(0x3b2ff000, MMU_DESC_PAGE);
  assert(inspect(0x3b300000).kind == MMU_DESC_UNMAPPED);
  assert(inspect(0x3b3ff000).kind == MMU_DESC_UNMAPPED);
  // Independently enumerate every reported L2 interval and page in the tail.
  for (unsigned int bank = 0; bank < 4; bank++) {
    paddr_t end = reported[bank].address + reported[bank].size;
    for (paddr_t pa = reported[bank].address; pa < end; pa += MMU_BLOCK_SIZE) {
      mmu_descriptor_info_t leaf = inspect(pa);
      assert(leaf.kind != MMU_DESC_UNMAPPED && leaf.physical_address == pa);
      if (pa >= 0x400000) assert(leaf.access_permissions == 0 && leaf.pxn && leaf.uxn);
    }
  }
  for (paddr_t pa = 0x3b200000; pa < 0x3b400000; pa += PAGE_SIZE)
    assert((inspect(pa).kind != MMU_DESC_UNMAPPED) == described(&m, pa));
  audit_corruption(&m, 0x3b300000, 0x3b2ff000);mapping_release();allocator(&m);
  assert(!page_claim_run(0x3b300000, 1));
  // Aligned, leading/trailing edges, single-block, shared block and union.
  const fdt_memory_range_t cases[][4] = {
    {{0,0x800000}},
    {{0,0x800000},{0x1001000,0x401000}},
    {{0,0x800000},{0x1001000,0x2000}},
    {{0,0x800000},{0x1001000,0x2000},{0x1005000,0x3000}},
    {{0,0x800000},{0x1000000,0x100000},{0x1100000,0x100000}},
    {{0,0x800000},{0x1001000,0x2000},{0x1003000,0x1000}},
    {{0,0x70000},{0x80000,0x780000},{0x70000,0x10000}},
    // Protected-prefix hole and partial first page table below the image.
    {{0x1000,0x3ff000},{0x500000,0x1000}}
  };
  const unsigned int sizes[] = {1,2,2,3,3,3,3,2};
  for (unsigned int c = 0; c < sizeof(sizes)/sizeof(sizes[0]); c++) {
    m = memory(cases[c], sizes[c]);build(&m);
    for (paddr_t pa = 0; pa < 0x1800000; pa += PAGE_SIZE)
      assert((inspect(pa).kind != MMU_DESC_UNMAPPED) == described(&m, pa));
    if (c == 3) {
      assert(upper.table_count == KERNEL_UPPER_BASE_TABLES +
          kernel_image_blocks(layout.kernel.end) + 1);
      audit_corruption(&m,0x1004000,0x1001000);
    }
    if (c == 4) mapped_ram(0x1000000,MMU_DESC_BLOCK);
    if (c == 7) assert(inspect(0).kind == MMU_DESC_UNMAPPED);
  }
  // Maximum inventory: two distinct boundaries for every non-kernel bank.
  fdt_memory_range_t maximal[FDT_MAX_MEMORY_BANKS] = {{0,0x801000}};
  for (unsigned int i = 1; i < FDT_MAX_MEMORY_BANKS; i++)
    maximal[i] = (fdt_memory_range_t){0x2000000ULL + i*0x800000ULL + 0x1000,
        0x202000};
  m = memory(maximal,FDT_MAX_MEMORY_BANKS);build(&m);
  assert(upper.table_count == KERNEL_UPPER_BASE_TABLES +
      kernel_image_blocks(layout.kernel.end) + 31);
  // Rejected geometry does not modify an existing sealed space or backing.
  const fdt_memory_range_t bad[] = {
    {0x1000001,4096}, {0x1000000,4097}, {0x1000000,0},
    {UINT64_MAX-4095,8192}, {0x200000000ULL,4096},
    {0xfbfff000,8192}, {0x1000,4096}
  };
  for (unsigned int i = 0; i < sizeof(bad)/sizeof(bad[0]); i++) {
    physmem_map_t invalid = memory((fdt_memory_range_t[]){{0,0x800000},bad[i]},2);
    uint64_t saved = upper_pages[0][0];size_t count = upper.table_count;
    assert(!kernel_ram_valid(&invalid));
    assert(!kernel_upper_table_count(&invalid,layout.kernel.end));
    assert(!kernel_upper_build(&upper,upper_refs,count,&invalid,&layout));
    assert(upper_pages[0][0] == saved && upper.table_count == count);
  }
  m.bank_count=FDT_MAX_MEMORY_BANKS+1;
  assert(!kernel_ram_valid(&m));
  assert(!kernel_upper_table_count(&m,layout.kernel.end));
  m=memory((fdt_memory_range_t[]){{0,0x800000}},1);
  assert(!kernel_upper_table_count(&m,0));
  assert(!kernel_upper_table_count(&m,KERNEL_IMAGE_LIMIT+4096));
  m=memory((fdt_memory_range_t[]){{0,0x100000},{0x200000,0x600000}},2);
  mmu_address_space_t rejected = {0};
  assert(!kernel_upper_build(&rejected,upper_refs,
      kernel_upper_table_count(&m,layout.kernel.end),&m,&layout));
  assert(rejected.state == MMU_SPACE_EMPTY);
  puts("RAM boundaries: exact EEPROM map, L2/L3 union, holes, permissions, allocator, corruption and capacity PASS");
  puts("CPU register activation, actual RAM accesses and DMA require target acceptance.");
  return 0;
}
