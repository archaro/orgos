// Copied only into disposable capacity fixtures. Never part of normal src/.
#include "console.h"
#include "kernel_address.h"
#include "kernel_image_layout.h"
#include "kernel_status.h"
#include "page.h"

#ifndef CAPACITY_CONSTANT_BYTES
#define CAPACITY_CONSTANT_BYTES 4096
#endif
const unsigned char capacity_fixture_constants[CAPACITY_CONSTANT_BYTES] = {
  [0] = 0x35, [CAPACITY_CONSTANT_BYTES - 1] = 0xa7
};
volatile uint64_t capacity_fixture_zero;
volatile uint64_t capacity_fixture_written = 0x12345678;
static bool early_ok;
extern char __image_phys_end[];

void capacity_fixture_early(void) {
  const volatile unsigned char *p = capacity_fixture_constants;
  early_ok = p[0] == 0x35 && p[CAPACITY_CONSTANT_BYTES - 1] == 0xa7 &&
      capacity_fixture_zero == 0 && capacity_fixture_written == 0x12345678;
  capacity_fixture_zero = 0xabcdef;
  capacity_fixture_written = 0x87654321;
}

// Existing allocator ownership is mandatory; no direct claim of raw RAM.
static bool tail_page(void) {
  paddr_t end = (uintptr_t)__image_phys_end;
  paddr_t top = kernel_image_blocks(end) * KERNEL_IMAGE_BLOCK_SIZE;
  const physmem_map_t *map = physmem_get_map();
  page_stats_t before, held, after;
  if (!map || !page_get_stats(&before))
    return false;
  for (paddr_t pa = end; pa < top; pa += PAGE_SIZE) {
    bool reserved = false;
    for (unsigned int i = 0; i < map->reservation_count; i++) {
      const physmem_reservation_t *r = &map->reservations[i];
      reserved |= r->size && pa < r->address + r->size &&
          r->address < pa + PAGE_SIZE;
    }
    if (reserved || !page_claim_run(pa, 1))
      continue;
    vaddr_t va;
    mmu_descriptor_info_t d;
    mmu_translation_t t;
    bool ok = kernel_ram_address(pa, PAGE_SIZE, &va) &&
        mmu_inspect(va, &d) && d.kind == MMU_DESC_PAGE &&
        d.physical_address == pa && d.access_permissions == 0 &&
        d.pxn && d.uxn && d.attr_index == MMU_ATTR_NORMAL_WB &&
        mmu_translate_write(va, &t) && !t.fault && t.physical_address == pa;
    if (ok) {
      volatile uint64_t *p = (volatile uint64_t *)(uintptr_t)va;
      for (unsigned int i = 0; i < PAGE_SIZE / sizeof(*p); i++)
        p[i] = pa ^ i;
      for (unsigned int i = 0; i < PAGE_SIZE / sizeof(*p); i++)
        ok &= p[i] == (pa ^ i);
    }
    ok &= page_get_stats(&held) &&
        held.allocated_pages == before.allocated_pages + 1 &&
        held.free_pages + 1 == before.free_pages &&
        held.reserved_pages == before.reserved_pages;
    bool freed = page_free(pa);
    ok &= freed && page_get_stats(&after) &&
        after.allocated_pages == before.allocated_pages &&
        after.free_pages == before.free_pages &&
        after.reserved_pages == before.reserved_pages;
    console_printf("Capacity fixture tail PA=0x%llx: %s\n",
        (unsigned long long)pa, ok ? "PASS" : "FAIL");
    return ok;
  }
  return false;
}

void capacity_fixture_check(void) {
  bool ok = early_ok && capacity_fixture_zero == 0xabcdef &&
      capacity_fixture_written == 0x87654321;
  const volatile unsigned char *p = capacity_fixture_constants;
  ok &= p[0] == 0x35 && p[CAPACITY_CONSTANT_BYTES - 1] == 0xa7;
  paddr_t first = 0, last = 0;
  mmu_descriptor_info_t d;
  mmu_translation_t t;
  for (unsigned int edge = 0; edge < 2; edge++) {
    const void *at = capacity_fixture_constants +
        (edge ? CAPACITY_CONSTANT_BYTES - 1 : 0);
    paddr_t pa;
    bool ro = kernel_pointer_physical(at, 1, &pa) &&
        mmu_inspect((uintptr_t)at, &d) && d.kind == MMU_DESC_PAGE &&
        d.access_permissions == 2 && d.pxn && d.uxn &&
        mmu_translate_write((uintptr_t)at, &t) && t.fault &&
        t.fault_status == 15;
    ok &= ro;
  }
  ok &= kernel_pointer_physical(capacity_fixture_constants, 1, &first) &&
      kernel_pointer_physical(capacity_fixture_constants +
          CAPACITY_CONSTANT_BYTES - 1, 1, &last);
  kernel_observation_t observation;
  kernel_observe(&observation);
  console_printf("Capacity fixture executed PC=0x%llx, constants "
      "PA=0x%llx..0x%llx\n", (unsigned long long)observation.pc,
      (unsigned long long)first, (unsigned long long)last);
  ok &= tail_page();
  console_printf("Capacity fixture: %s (early and final accesses; "
      "write translations, no attempted EL1 RO write)\n", ok ? "PASS" : "FAIL");
}
