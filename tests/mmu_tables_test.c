#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "mmu_tables.h"

#define PAGE MMU_PAGE_SIZE
#define BLOCK MMU_BLOCK_SIZE
#define LIMIT (1ULL << 36)
static uint64_t pages[11][512] __attribute__((aligned(4096)));
static uint64_t snapshot[11][512];
static mmu_table_ref_t refs[11];
static const mmu_mapping_attrs_t normal = {
  .attr_index = 2, .ap = 1, .shareability = 3,
  .access_flag = true, .pxn = true, .uxn = true
};

static void registration(void) {
  for (unsigned i = 0; i < 11; i++)
    refs[i] = (mmu_table_ref_t){pages[i], 0x1000000 + i * PAGE,
                              i == 0 ? 1 : i == 10 ? 3 : 2};
}

static mmu_address_space_t hierarchy(void) {
  registration();
  mmu_address_space_t space = {0};
  assert(mmu_space_init(&space, MMU_GEOMETRY_4K_36BIT, refs, 11,
                        refs[0].physical));
  assert(mmu_space_link_table(&space, 0, 1, refs[1].physical));
  assert(mmu_space_link_table(&space, 0, 2, refs[10].physical));
  return space;
}

static void descriptors(void) {
  uint64_t d = 0;
  assert(mmu_table_descriptor(0x12345000, &d));
  assert(d == 0x12345003);
  assert(mmu_leaf_descriptor(0x12345000, MMU_DESC_PAGE, normal, &d));
  assert(d == (0x12345000ULL | 3 | (2 << 2) | (1 << 6) |
               (3 << 8) | (1 << 10) | (1ULL << 53) | (1ULL << 54)));
  assert(mmu_leaf_descriptor(LIMIT - BLOCK, MMU_DESC_BLOCK, normal, &d));
  assert((d & 3) == 1 && (d & (LIMIT - BLOCK)) == LIMIT - BLOCK);
  for (unsigned ap = 0; ap < 4; ap++) {
    for (unsigned attr = 0; attr < 3; attr++) {
      for (unsigned sh = 0; sh < 4; sh++) {
        mmu_mapping_attrs_t a = {attr, ap, sh, false, false, false};
        bool ok = mmu_leaf_descriptor(0, MMU_DESC_PAGE, a, &d);
        assert(ok == (sh != 1));
        if (ok)
          assert(d == (3ULL | (attr << 2) | (ap << 6) | (sh << 8)));
      }
    }
  }
  d = 0xdeadbeef;
  assert(!mmu_table_descriptor(1, &d));
  assert(!mmu_table_descriptor(LIMIT, &d));
  assert(!mmu_table_descriptor(0, NULL));
  assert(!mmu_leaf_descriptor(PAGE, MMU_DESC_BLOCK, normal, &d));
  assert(!mmu_leaf_descriptor(1, MMU_DESC_PAGE, normal, &d));
  assert(!mmu_leaf_descriptor(LIMIT, MMU_DESC_PAGE, normal, &d));
  assert(!mmu_leaf_descriptor(0, MMU_DESC_UNMAPPED, normal, &d));
  assert(!mmu_leaf_descriptor(0, (mmu_descriptor_kind_t)99, normal, &d));
  assert(!mmu_leaf_descriptor(0, MMU_DESC_PAGE, normal, NULL));
  mmu_mapping_attrs_t bad = normal;
  bad.ap = 4;
  assert(!mmu_leaf_descriptor(0, MMU_DESC_PAGE, bad, &d));
  bad = normal;
  bad.attr_index = 3;
  assert(!mmu_leaf_descriptor(0, MMU_DESC_PAGE, bad, &d));
  bad = normal;
  bad.shareability = 4;
  assert(!mmu_leaf_descriptor(0, MMU_DESC_PAGE, bad, &d));
  assert(d == 0xdeadbeef);
}

static void inspection_and_roots(void) {
  mmu_address_space_t a = hierarchy();
  assert(mmu_space_map(&a, 0x4000, 0x32000, 2 * PAGE,
                       MMU_DESC_PAGE, normal));
  assert(mmu_space_map(&a, BLOCK, 8 * BLOCK, 2 * BLOCK,
                       MMU_DESC_BLOCK, normal));
  mmu_descriptor_info_t info;
  assert(mmu_space_inspect(&a, 0x4123, &info));
  assert(info.kind == MMU_DESC_PAGE && info.level == 3);
  assert(info.virtual_address == 0x4123 && info.physical_address == 0x32123);
  assert(info.mapping_size == PAGE && info.attr_index == 2);
  assert(info.access_permissions == 1 && !info.read_only);
  assert(info.pxn && info.uxn && info.access_flag);
  assert(((info.leaf_descriptor >> 8) & 3) == 3);
  assert(info.l1_descriptor == (refs[1].physical | 3));
  assert(info.l2_descriptor == (refs[10].physical | 3));
  assert(info.l3_descriptor == pages[10][4]);
  assert(mmu_space_inspect(&a, BLOCK + 0x12345, &info));
  assert(info.kind == MMU_DESC_BLOCK && info.level == 2);
  assert(info.physical_address == 8 * BLOCK + 0x12345);
  assert(info.mapping_size == BLOCK && info.l3_descriptor == 0);
  assert(mmu_space_inspect(&a, 0x9000, &info));
  assert(info.kind == MMU_DESC_UNMAPPED && info.level == 3);
  assert(mmu_space_inspect(&a, 3 * BLOCK, &info));
  assert(info.kind == MMU_DESC_UNMAPPED && info.level == 2);
  assert(mmu_space_inspect(&a, MMU_L1_SIZE, &info));
  assert(info.kind == MMU_DESC_UNMAPPED && info.level == 1);
  assert(!mmu_space_inspect(&a, LIMIT, &info));
  assert(!mmu_space_inspect(&a, 0, NULL));

  // A second hierarchy uses different CPU pages and different physical
  // registrations. Its root is deliberately not the first registration.
  static uint64_t other[3][512] __attribute__((aligned(4096)));
  mmu_table_ref_t second[] = {
    {other[0], 0x2100000, 3}, {other[1], 0x2110000, 1},
    {other[2], 0x2120000, 2}
  };
  mmu_address_space_t b = {0};
  assert(mmu_space_init(&b, MMU_GEOMETRY_4K_36BIT, second, 3,
                        second[1].physical));
  assert(mmu_space_link_table(&b, 0, 1, second[2].physical));
  assert(mmu_space_link_table(&b, 0, 2, second[0].physical));
  mmu_mapping_attrs_t ro = {0, 3, 0, true, true, false};
  assert(mmu_space_map(&b, 0x4000, 0x45000, PAGE, MMU_DESC_PAGE, ro));
  assert(mmu_space_inspect(&b, 0x4123, &info));
  assert(info.physical_address == 0x45123 && info.read_only);
  assert(info.attr_index == 0 && info.access_permissions == 3);
  assert(info.pxn && !info.uxn && ((info.leaf_descriptor >> 8) & 3) == 0);
  assert(mmu_space_inspect(&a, 0x4123, &info));
  assert(info.physical_address == 0x32123);

  // A corrupt/unsupported descriptor is rejected, never followed as a
  // CPU pointer. These deliberate raw edits are inspector-negative tests.
  uint64_t saved = other[1][0];
  other[1][0] = 0x34567003; // Unregistered table PA.
  assert(!mmu_space_inspect(&b, 0x4000, &info));
  other[1][0] = second[0].physical | 3; // Wrong registered level.
  assert(!mmu_space_inspect(&b, 0x4000, &info));
  other[1][0] = saved | (1ULL << 63); // Unsupported table attributes.
  assert(!mmu_space_inspect(&b, 0x4000, &info));
  other[1][0] = 1; // Unsupported L1 block.
  assert(!mmu_space_inspect(&b, 0x4000, &info));
  other[1][0] = saved;
  saved = other[0][4];
  const uint64_t invalid[] = {saved & ~2ULL, saved | (1ULL << 36),
                             saved | (1ULL << 11), saved | (1ULL << 8)};
  for (unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
    other[0][4] = invalid[i];
    assert(!mmu_space_inspect(&b, 0x4000, &info));
  }
  other[0][4] = saved;
  assert(mmu_space_seal(&b));
  assert(mmu_space_inspect(&b, 0x4123, &info));
  b.state = MMU_SPACE_ACTIVE; // Boot's state transition, no activation.
  assert(mmu_space_inspect(&b, 0x4123, &info));
  assert(!mmu_space_map(&b, 0x5000, 0, PAGE, MMU_DESC_PAGE, normal));
  assert(!mmu_space_link_table(&b, MMU_L1_SIZE, 1, second[2].physical));
  assert(!mmu_space_init(&b, MMU_GEOMETRY_4K_36BIT, second, 3,
                         second[1].physical));
}

static void unchanged(void) {
  assert(memcmp(snapshot, pages, sizeof(pages)) == 0);
}

static void failures_are_atomic(void) {
  mmu_address_space_t space = hierarchy();
  assert(mmu_space_map(&space, 0x5000, 0x32000, PAGE, MMU_DESC_PAGE, normal));
  memcpy(snapshot, pages, sizeof(pages));
  // The first slot is free, the second conflicts. Neither may change.
  assert(!mmu_space_map(&space, 0x4000, 0x40000, 3 * PAGE,
                        MMU_DESC_PAGE, normal));
  unchanged();
  assert(!mmu_space_map(&space, 0x5000, 0x32000, PAGE, MMU_DESC_PAGE, normal));
  unchanged();
  assert(!mmu_space_map(&space, BLOCK - PAGE, 0, 2 * PAGE,
                        MMU_DESC_PAGE, normal)); // Next L3 table missing.
  unchanged();
  assert(!mmu_space_map(&space, 0, 0, BLOCK, MMU_DESC_BLOCK, normal));
  unchanged();
  assert(!mmu_space_map(&space, MMU_L1_SIZE - BLOCK, 0, 2 * BLOCK,
                        MMU_DESC_BLOCK, normal)); // Next L2 missing.
  unchanged();
  assert(!mmu_space_map(&space, 1, 0, PAGE, MMU_DESC_PAGE, normal));
  assert(!mmu_space_map(&space, 0, 1, PAGE, MMU_DESC_PAGE, normal));
  assert(!mmu_space_map(&space, 0, 0, PAGE + 1, MMU_DESC_PAGE, normal));
  assert(!mmu_space_map(&space, 0, 0, 0, MMU_DESC_PAGE, normal));
  assert(!mmu_space_map(&space, 0, 0, PAGE, MMU_DESC_UNMAPPED, normal));
  assert(!mmu_space_map(&space, LIMIT, 0, PAGE, MMU_DESC_PAGE, normal));
  assert(!mmu_space_map(&space, 0, LIMIT, PAGE, MMU_DESC_PAGE, normal));
  assert(!mmu_space_map(&space, LIMIT - PAGE, 0, 2 * PAGE,
                        MMU_DESC_PAGE, normal));
  assert(!mmu_space_map(&space, 0, LIMIT - PAGE, 2 * PAGE,
                        MMU_DESC_PAGE, normal));
  assert(!mmu_space_map(&space, 0, 0, UINT64_MAX, MMU_DESC_PAGE, normal));
  mmu_mapping_attrs_t bad = normal;
  bad.ap = 4;
  assert(!mmu_space_map(&space, 0, 0, PAGE, MMU_DESC_PAGE, bad));
  assert(!mmu_space_link_table(&space, 0, 1, refs[2].physical));
  assert(!mmu_space_link_table(&space, MMU_L1_SIZE, 1, refs[1].physical));
  assert(!mmu_space_link_table(&space, 1, 1, refs[2].physical));
  assert(!mmu_space_link_table(&space, LIMIT, 1, refs[2].physical));
  assert(!mmu_space_link_table(&space, BLOCK, 2, 0x55555000));
  assert(!mmu_space_link_table(&space, BLOCK, 2, refs[2].physical));
  assert(!mmu_space_link_table(&space, 0, 3, refs[10].physical));
  unchanged();
  assert(mmu_space_seal(&space));
  assert(!mmu_space_seal(&space));
  assert(!mmu_space_map(&space, 0, 0, PAGE, MMU_DESC_PAGE, normal));
  assert(!mmu_space_link_table(&space, MMU_L1_SIZE, 1, refs[2].physical));
  unchanged();

  space = (mmu_address_space_t){0};
  mmu_geometry_t bad_geometry = MMU_GEOMETRY_4K_36BIT;
  bad_geometry.va_bits = 48;
  assert(!mmu_space_init(&space, bad_geometry, refs, 11, refs[0].physical));
  assert(!mmu_space_init(&space, MMU_GEOMETRY_4K_36BIT, refs, 0, 0));
  assert(!mmu_space_init(&space, MMU_GEOMETRY_4K_36BIT, refs, 11, 0));
  mmu_table_ref_t saved = refs[10];
  refs[10].physical = refs[1].physical;
  assert(!mmu_space_init(&space, MMU_GEOMETRY_4K_36BIT, refs, 11,
                         refs[0].physical));
  refs[10] = saved;
  refs[10].entries = refs[1].entries;
  assert(!mmu_space_init(&space, MMU_GEOMETRY_4K_36BIT, refs, 11,
                         refs[0].physical));
  refs[10] = saved;
  refs[10].physical++;
  assert(!mmu_space_init(&space, MMU_GEOMETRY_4K_36BIT, refs, 11,
                         refs[0].physical));
  refs[10] = saved;
  refs[10].entries++;
  assert(!mmu_space_init(&space, MMU_GEOMETRY_4K_36BIT, refs, 11,
                         refs[0].physical));
  refs[10] = saved;
  refs[10].level = 4;
  assert(!mmu_space_init(&space, MMU_GEOMETRY_4K_36BIT, refs, 11,
                         refs[0].physical));
  refs[10] = saved;
  unchanged();
  assert(space.state == MMU_SPACE_EMPTY);

  // Last legal VA/PA page, including offsets up to the boundary.
  assert(mmu_space_init(&space, MMU_GEOMETRY_4K_36BIT, refs, 11,
                        refs[0].physical));
  assert(mmu_space_link_table(&space, LIMIT - MMU_L1_SIZE, 1,
                              refs[1].physical));
  assert(mmu_space_link_table(&space, LIMIT - BLOCK, 2, refs[10].physical));
  assert(mmu_space_map(&space, LIMIT - PAGE, LIMIT - 2 * PAGE, PAGE,
                       MMU_DESC_PAGE, normal));
  mmu_descriptor_info_t info;
  assert(mmu_space_inspect(&space, LIMIT - 1, &info));
  assert(info.physical_address == LIMIT - PAGE - 1);
}

static void upper_geometry(void) {
  static uint64_t table[4][512] __attribute__((aligned(4096)));
  static uint64_t snapshot[4][512];
  mmu_table_ref_t refs[] = {
    {table[0], 0x180000, 1}, {table[1], 0x181000, 2},
    {table[2], 0x182000, 2}, {table[3], 0x183000, 3}
  };
  mmu_address_space_t space = {0};
  mmu_geometry_t geometry = MMU_GEOMETRY_TTBR1_4K_39BIT;
  assert(mmu_space_init(&space, geometry, refs, 4, refs[0].physical));
  assert(space.mair == MMU_MAIR_DEVICE_NC_WB);
  assert(space.tcr == MMU_TCR_DUAL_4K);
  assert(((space.tcr >> 16) & 63) == 25);
  assert(((space.tcr >> 30) & 3) == 2); // TG1 differs from TG0 encoding.
  assert(((space.tcr >> 28) & 3) == 3);
  assert(((space.tcr >> 24) & 3) == 1 && ((space.tcr >> 26) & 3) == 1);
  assert((space.tcr & (1ULL << 23)) == 0); // Upper walks remain enabled.
  assert((space.tcr & 63) == 28 && ((space.tcr >> 32) & 7) == 1);
  mmu_mapping_attrs_t attrs = {2, 0, 3, true, true, true};
  assert(mmu_space_link_table(&space, MMU_TTBR1_BASE, 1, refs[1].physical));
  vaddr_t last_region = UINT64_MAX - (MMU_L1_SIZE - 1);
  vaddr_t last_block = UINT64_MAX - (MMU_BLOCK_SIZE - 1);
  vaddr_t last_page = UINT64_MAX - 4095;
  assert(mmu_space_link_table(&space, last_region, 1, refs[2].physical));
  assert(mmu_space_link_table(&space, last_block, 2, refs[3].physical));
  assert(table[0][0] == (refs[1].physical | 3));
  assert(table[0][511] == (refs[2].physical | 3));
  assert(table[2][511] == (refs[3].physical | 3));
  assert(mmu_space_map(&space, MMU_TTBR1_BASE, 0x4000000, MMU_BLOCK_SIZE,
                        MMU_DESC_BLOCK, attrs));
  assert(mmu_space_map(&space, last_page, (1ULL << 36) - 4096,
                        4096, MMU_DESC_PAGE, attrs));
  mmu_descriptor_info_t info;
  assert(mmu_space_inspect(&space, MMU_TTBR1_BASE + 0x123, &info));
  assert(info.kind == MMU_DESC_BLOCK && info.physical_address == 0x4000123);
  assert(mmu_space_inspect(&space, UINT64_MAX, &info));
  assert(info.kind == MMU_DESC_PAGE);
  assert(info.physical_address == (1ULL << 36) - 1);
  assert(info.virtual_address == UINT64_MAX);
  assert(info.pxn && info.uxn && info.access_permissions == 0);
  assert(mmu_space_inspect(&space, MMU_TTBR1_BASE + MMU_BLOCK_SIZE, &info));
  assert(info.kind == MMU_DESC_UNMAPPED && info.level == 2);
  const vaddr_t invalid[] = {0, 1ULL << 36, (1ULL << 39) - 1,
    MMU_TTBR1_BASE - 1, MMU_TTBR1_BASE ^ (1ULL << 63),
    MMU_TTBR1_BASE ^ (1ULL << 56)};
  memcpy(snapshot, table, sizeof(table));
  for (unsigned int i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
    assert(!mmu_space_inspect(&space, invalid[i], &info));
    assert(!mmu_space_map(&space, invalid[i], 0, 4096, MMU_DESC_PAGE, attrs));
    assert(!mmu_space_link_table(&space, invalid[i], 1, refs[1].physical));
  }
  assert(!mmu_space_map(&space, last_page, 0, 8192, MMU_DESC_PAGE, attrs));
  // First free page followed by conflict; preflight must leave both alone.
  assert(!mmu_space_map(&space, last_page - 4096, 0, 8192,
                         MMU_DESC_PAGE, attrs));
  assert(!mmu_space_map(&space, MMU_TTBR1_BASE + 1, 0, 4096,
                         MMU_DESC_PAGE, attrs));
  assert(!mmu_space_map(&space, MMU_TTBR1_BASE, 1, MMU_BLOCK_SIZE,
                         MMU_DESC_BLOCK, attrs));
  assert(!mmu_space_map(&space, last_page - 4096, 1ULL << 36,
                         4096, MMU_DESC_PAGE, attrs));
  assert(memcmp(snapshot, table, sizeof(table)) == 0);
  assert(mmu_space_seal(&space));
  assert(!mmu_space_map(&space, last_page - 4096, 0, 4096,
                         MMU_DESC_PAGE, attrs));
  assert(memcmp(snapshot, table, sizeof(table)) == 0);
  mmu_address_space_t empty = {0};
  geometry.region = (mmu_region_t)9;
  assert(!mmu_space_init(&empty, geometry, refs, 4, refs[0].physical));
  geometry = MMU_GEOMETRY_4K_36BIT;
  geometry.va_bits = 39; // Unsupported lower geometry remains rejected.
  assert(!mmu_space_init(&empty, geometry, refs, 4, refs[0].physical));
  assert(memcmp(snapshot, table, sizeof(table)) == 0);
}

int main(void) {
  descriptors();
  inspection_and_roots();
  failures_are_atomic();
  upper_geometry();
  puts("MMU descriptors, lower/upper geometry, inspection and atomicity: PASS");
  return 0;
}
