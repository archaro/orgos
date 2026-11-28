#pragma once
#include "mmu_c_test.h"

typedef struct {
  // Code/data symbols are actual high VMAs; low_return is deliberately low.
  mmu_c_manifest_t virtual;
  // Explicit physical page ranges emitted by the linker manifest.
  mmu_boot_range_t text_load, ro_load, rw_load;
} mmu_fixed_layout_t;
typedef struct {
  bool layout_verified;
  mmu_fixed_layout_t layout;
  mmu_c_result_t execution;
} mmu_fixed_result_t;

// Pure layout validation. Conversion is solely for physical policy checks;
// compiled high C references its own linked symbols without conversion.
bool mmu_fixed_manifest(const mmu_fixed_layout_t *layout,
    const mmu_boot_layout_t *boot, mmu_c_manifest_t *physical);
bool mmu_fixed_run(mmu_high_test_control_t *owner,
    const mmu_fixed_layout_t *layout, const volatile uint64_t *low_ro,
    volatile mmu_c_storage_t *low_rw, mmu_fixed_result_t *result);
bool mmu_fixed_test(mmu_fixed_result_t *result);
