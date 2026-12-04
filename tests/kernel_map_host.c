// Production construction/validation and allocator, synthetic physical RAM.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "kernel_map.h"
#include "kernel_user_code.h"
#include "application_image.h"
#include "page.h"

#ifndef TEST_DIAGNOSTIC_PA
#define TEST_DIAGNOSTIC_PA 0xe2000
#endif
#define STR1(x) #x
#define STR(x) STR1(x)
__asm__(".global __el0_text_start, __el0_text_end\n"
        ".set __el0_text_start," STR(TEST_DIAGNOSTIC_PA) "\n"
        ".set __el0_text_end," STR(TEST_DIAGNOSTIC_PA) "+4096\n");
const unsigned char __app_payload_start[8200];
const application_image_t application_image = {
  .text = {.start = EL0_APP_TEXT_VA, .end = EL0_APP_TEXT_VA + 64,
      .mapping_end = EL0_APP_TEXT_VA + 4096},
  .constants = {.start = EL0_APP_RODATA_VA, .end = EL0_APP_RODATA_VA + 16,
      .mapping_end = EL0_APP_RODATA_VA + 4096},
  .payload_size = 8200
};
static kernel_layout_t layout;
static uint64_t pages[KERNEL_UPPER_TABLE_CAPACITY + 10][512]
    __attribute__((aligned(4096)));
static mmu_table_ref_t refs[KERNEL_UPPER_TABLE_CAPACITY + 10];
static mmu_address_space_t upper, user;
static physmem_map_t ram;
static unsigned int checks;

bool application_image_valid(void) { return true; }
paddr_t application_data_physical(unsigned int id) {
  return layout.app_data[id].start;
}
bool kernel_pointer_physical(const void *p, size_t size, paddr_t *pa) {
  if (p == __app_payload_start && size <= sizeof(__app_payload_start)) {
    *pa = layout.app_payload.start;
    return true;
  }
  uintptr_t offset = (uintptr_t)p - (uintptr_t)pages;
  if (offset < sizeof(pages) && size <= sizeof(pages) - offset) {
    *pa = layout.bss.start + offset;
    return true;
  }
  return false;
}

static void prepare(paddr_t end) {
  memset(&upper, 0, sizeof(upper));
  memset(&user, 0, sizeof(user));
  memset(pages, 0, sizeof(pages));
  paddr_t code = TEST_DIAGNOSTIC_PA;
  layout = (kernel_layout_t){
    .kernel = {0x80000, end}, .text = {0x96000, code},
    .el0_text = {code, code + 4096},
    .rodata = {code + 4096, code + 0x11000},
    .data = {code + 0x11000, code + 0x12000},
    .bss = {code + 0x12000, end - 0x8000},
    .stack = {end - 0x8000, end - 0x4000},
    .el0_stack = {{end - 0x4000, end - 0x3000},
                  {end - 0x3000, end - 0x2000}},
    .app_data = {{end - 0x2000, end - 0x1000}, {end - 0x1000, end}},
    .app_payload = {code + 0x3000, code + 0x3000 + 8200},
    .app_text = {code + 0x3000, code + 0x4000},
    .app_constants = {code + 0x4000, code + 0x5000}
  };
  for (unsigned int t = 0; t < KERNEL_UPPER_TABLE_CAPACITY + 10; t++) {
    unsigned int u = t - KERNEL_UPPER_TABLE_CAPACITY;
    refs[t] = (mmu_table_ref_t){pages[t], layout.bss.start + t * 4096,
        t < KERNEL_UPPER_TABLE_CAPACITY ?
          (t == 0 ? 1U : t < 10 ? 2U : 3U) :
          (u % 5 == 0 ? 1U : u % 5 == 2 || u % 5 == 4 ? 3U : 2U)};
  }
  ram = (physmem_map_t){.banks = {{0, 32 * MMU_BLOCK_SIZE},
                                 {40 * MMU_BLOCK_SIZE, MMU_BLOCK_SIZE}},
      .bank_count = 2};
}
static size_t count(void) {
  return KERNEL_UPPER_BASE_TABLES + kernel_image_blocks(layout.kernel.end);
}
static bool build(void) {
  return kernel_upper_build(&upper, refs, count(), &ram, &layout);
}
static bool valid(void) { return kernel_upper_valid(&upper, &ram, &layout); }
static void corrupt(unsigned int t, unsigned int i, uint64_t value) {
  uint64_t old = pages[t][i];
  pages[t][i] = value;
  assert(!valid());
  pages[t][i] = old;
  assert(valid());
  checks++;
}
static void positive(paddr_t end) {
  prepare(end);
  assert(build() && valid());
  unsigned int n = kernel_image_blocks(end);
  mmu_descriptor_info_t info;
  assert(mmu_space_inspect(&upper, MMU_TTBR1_BASE + end, &info));
  if (end < n * MMU_BLOCK_SIZE)
    assert(info.kind == MMU_DESC_PAGE && info.access_permissions == 0 &&
           info.pxn && info.uxn && info.physical_address == end);
  assert(mmu_space_inspect(&upper, MMU_TTBR1_BASE + n * MMU_BLOCK_SIZE,
                           &info) && info.kind == MMU_DESC_BLOCK);
  assert(mmu_space_inspect(&upper, MMU_TTBR1_BASE + 35 * MMU_BLOCK_SIZE,
                           &info) && info.kind == MMU_DESC_UNMAPPED);
  for (unsigned int id = 0; id < 2; id++) {
    user = (mmu_address_space_t){0};
    mmu_table_ref_t *u = refs + KERNEL_UPPER_TABLE_CAPACITY + id * 5;
    assert(kernel_user_build(&user, u, &layout, id));
    assert(user.table_count == 5 && kernel_user_valid(&user, &layout, id));
    paddr_t code_pa;
    assert(kernel_user_instruction_valid(&user, TEST_DIAGNOSTIC_PA, &code_pa));
    assert(code_pa == TEST_DIAGNOSTIC_PA);
    assert(mmu_space_inspect(&user, TEST_DIAGNOSTIC_PA, &info) &&
           info.kind == MMU_DESC_PAGE && !info.uxn && info.pxn &&
           info.access_permissions == 3);
    assert(mmu_space_inspect(&user, layout.el0_stack[id].start, &info) &&
           info.kind == MMU_DESC_UNMAPPED);
    assert(kernel_user_alias_fault(layout.el0_stack[id].start) ==
        (layout.el0_stack[id].start / MMU_BLOCK_SIZE ==
         TEST_DIAGNOSTIC_PA / MMU_BLOCK_SIZE ? 7U : 6U));
    assert(kernel_user_alias_fault(TEST_DIAGNOSTIC_PA) == 0);
    assert(kernel_user_alias_fault(MMU_L1_SIZE) == 0);
    unsigned int index = TEST_DIAGNOSTIC_PA / MMU_BLOCK_SIZE;
    uint64_t old = u[1].entries[index];
    u[1].entries[index] = 0;
    assert(!kernel_user_valid(&user, &layout, id));
    u[1].entries[index] = old;
    u[2].entries[(TEST_DIAGNOSTIC_PA / 4096 + 1) % 512] =
        u[2].entries[TEST_DIAGNOSTIC_PA / 4096 % 512];
    assert(!kernel_user_valid(&user, &layout, id));
  }
  // Corrupt each active protected link and a leaf of each table.
  for (unsigned int i = 0; i < n; i++) {
    corrupt(1, i, 0);
    corrupt(1, i, (i * MMU_BLOCK_SIZE) | 0x0060000000000709ULL);
    corrupt(10 + i, 0, 0);
    corrupt(10 + i, 1, pages[10 + i][1] ^ (1ULL << 53));
  }
  paddr_t protection_pages[] = {layout.text.start, layout.rodata.start,
      layout.stack.start, layout.el0_text.start};
  for (unsigned int i = 0; i < 4; i++) {
    paddr_t pa = protection_pages[i];
    unsigned int table = 10 + pa / MMU_BLOCK_SIZE;
    unsigned int slot = pa / MMU_PAGE_SIZE % MMU_TABLE_ENTRIES;
    corrupt(table, slot, pages[table][slot] ^ (1ULL << 7));
  }
  if (n < KERNEL_IMAGE_L3_CAPACITY)
    corrupt(1, 0, refs[10 + n].physical | 3); // Inactive capacity.
  corrupt(0, 100, refs[1].physical | 3);
  corrupt(1, 35, pages[1][16]); // RAM hole must remain absent.
  size_t old_count = upper.table_count;
  upper.table_count--;
  assert(!valid());
  upper.table_count = old_count;
  ram.reservations[0] = (physmem_reservation_t){0x80000, end - 0x80000,
      PHYSMEM_RESERVED_KERNEL};
  ram.reservations[1] = ram.reservations[0]; // Legitimate overlap, count once.
  ram.reservation_count = 2;
  assert(page_init(&ram));
  page_stats_t before, after;
  assert(page_get_stats(&before));
  assert(before.reserved_pages == (end - 0x80000) / 4096);
  for (paddr_t pa = 0x80000; pa < end; pa += 4096)
    assert(!page_claim_run(pa, 1));
  if (end < n * MMU_BLOCK_SIZE) {
    assert(page_claim_run(end, 1));
    assert(page_get_stats(&after) &&
           after.allocated_pages == before.allocated_pages + 1);
    assert(page_free(end));
    assert(page_get_stats(&after) &&
           after.allocated_pages == before.allocated_pages &&
           after.free_pages == before.free_pages &&
           after.reserved_pages == before.reserved_pages);
  }
  checks++;
}

int main(void) {
  assert(kernel_image_blocks(0) == 0);
  assert(kernel_image_blocks(UINT64_MAX) == 0);
  for (unsigned int n = 1; n <= KERNEL_IMAGE_L3_CAPACITY; n++) {
    paddr_t boundary = n * MMU_BLOCK_SIZE;
    assert(kernel_image_blocks(boundary - 1) == n);
    assert(kernel_image_blocks(boundary) == n);
    assert(kernel_image_blocks(boundary + 1) ==
        (n == KERNEL_IMAGE_L3_CAPACITY ? 0 : n + 1));
    if (boundary > TEST_DIAGNOSTIC_PA + 0x40000) {
      positive(boundary - 4096);
      positive(boundary);
      if (boundary < KERNEL_IMAGE_LIMIT)
        positive(boundary + 4096);
    }
  }
  prepare(KERNEL_IMAGE_LIMIT + 4096);
  assert(!build());
  prepare(4 * MMU_BLOCK_SIZE);
  assert(!kernel_upper_build(&upper, refs, count() - 1, &ram, &layout));
  refs[10].level = 2;
  assert(!build());
  refs[10].level = 3;
  refs[10].entries = refs[11].entries;
  assert(!build());
  prepare(4 * MMU_BLOCK_SIZE);
  refs[10].physical = refs[11].physical;
  assert(!build());
  prepare(4 * MMU_BLOCK_SIZE);
  refs[10] = refs[11];
  assert(!build());
  prepare(4 * MMU_BLOCK_SIZE);
  refs[10].physical = layout.kernel.end;
  assert(!build());
  prepare(4 * MMU_BLOCK_SIZE);
  layout.stack.start = layout.bss.end - 4096;
  assert(!build());
  prepare(4 * MMU_BLOCK_SIZE);
  ram.banks[0].size--;
  assert(!build());
  printf("PASS: %u mapping/allocator cases, diagnostic PA=0x%x; "
      "production maps, exact mutations and reserved/free page checks\n",
      checks, TEST_DIAGNOSTIC_PA);
}
