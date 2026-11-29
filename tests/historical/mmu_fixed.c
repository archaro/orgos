#include "mmu_fixed.h"

// Match the assembly manifest's words. No C access to a high symbol is
// needed while constructing tables or fetching the diagnostic entry.
_Static_assert(offsetof(mmu_fixed_layout_t, text_load) == 15U * 8U,
               "fixed manifest physical offset");
_Static_assert(sizeof(mmu_fixed_layout_t) == 21U * 8U,
               "fixed manifest size");
static bool page(mmu_boot_range_t load, mmu_boot_range_t policy,
                   mmu_boot_range_t kernel) {
  return !(load.start & 4095U) && load.start >= kernel.start &&
      load.end <= kernel.end && load.start >= policy.start &&
      load.end > load.start && load.end - load.start == 4096U &&
      load.end <= policy.end;
}
static bool code_address(vaddr_t va, const mmu_fixed_layout_t *l,
                          bool end) {
  vaddr_t first = MMU_TTBR1_BASE + l->text_load.start;
  vaddr_t limit = MMU_TTBR1_BASE + l->text_load.end;
  return !(va & 3U) && va >= first && (end ? va <= limit : va < limit);
}
bool mmu_fixed_manifest(const mmu_fixed_layout_t *l,
    const mmu_boot_layout_t *boot, mmu_c_manifest_t *physical) {
  if (!l || !boot || !physical ||
      boot->kernel.end > 0x200000U ||
      !page(l->text_load, boot->text, boot->kernel) ||
      !page(l->ro_load, boot->rodata, boot->kernel) ||
      !page(l->rw_load, boot->data, boot->kernel) ||
      l->virtual.start != MMU_TTBR1_BASE + l->text_load.start ||
      l->virtual.end <= l->virtual.start ||
      l->virtual.end - l->virtual.start > 2048U ||
      !code_address(l->virtual.end, l, true) ||
      !code_address(l->virtual.entry, l, false) ||
      l->virtual.ro != MMU_TTBR1_BASE + l->ro_load.start ||
      l->virtual.rw != MMU_TTBR1_BASE + l->rw_load.start ||
      (l->virtual.low_return & 3U) ||
      l->virtual.low_return < boot->text.start ||
      l->virtual.low_return >= l->text_load.start ||
      l->virtual.function[2].start != l->virtual.start ||
      l->virtual.function[2].end != l->virtual.function[1].start ||
      l->virtual.function[1].end != l->virtual.function[0].start ||
      l->virtual.function[0].end != l->virtual.end ||
      l->virtual.entry != l->virtual.function[0].start)
    return false;
  mmu_c_manifest_t p = l->virtual;
  p.start -= MMU_TTBR1_BASE;
  p.end -= MMU_TTBR1_BASE;
  p.entry -= MMU_TTBR1_BASE;
  p.ro -= MMU_TTBR1_BASE;
  p.rw -= MMU_TTBR1_BASE;
  for (unsigned int i = 0; i < 3; i++) {
    mmu_boot_range_t f = l->virtual.function[i];
    if (!code_address(f.start, l, false) ||
        !code_address(f.end, l, true) || f.end <= f.start ||
        !code_address(l->virtual.site[i], l, false) ||
        l->virtual.site[i] < f.start || l->virtual.site[i] >= f.end)
      return false;
    p.function[i].start -= MMU_TTBR1_BASE;
    p.function[i].end -= MMU_TTBR1_BASE;
    p.site[i] -= MMU_TTBR1_BASE;
  }
  *physical = p;
  return true;
}
bool mmu_fixed_run(mmu_high_test_control_t *owner,
    const mmu_fixed_layout_t *layout, const volatile uint64_t *low_ro,
    volatile mmu_c_storage_t *low_rw, mmu_fixed_result_t *r) {
  if (!r) return false;
  *r = (mmu_fixed_result_t){0};
  r->execution.status = "Fixed link layout rejected";
  mmu_c_manifest_t physical;
  if (!owner || owner->busy ||
      !mmu_fixed_manifest(layout, &owner->layout, &physical))
    return false;
  r->layout_verified = true;
  r->layout = *layout;
  // This reuses the F6 entry, AAPCS64 and hardware evidence contract.
  // The fixed C entry consumes only x0 and uses its own high-linked data.
  return mmu_c_run_fixed(owner, &physical, low_ro, low_rw, &r->execution);
}
