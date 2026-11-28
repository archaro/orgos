#include <assert.h>
#include <stdio.h>
#include "mmu_c_test.h"

extern const uint64_t mmu_fixed_inputs[3];
extern volatile mmu_c_storage_t mmu_fixed_output;
uint64_t mmu_fixed_outer(mmu_c_evidence_t *e);

int main(void) {
  mmu_c_evidence_t e = {0};
  assert(mmu_fixed_output.guard_before == MMU_C_GUARD_BEFORE);
  assert(mmu_fixed_output.guard_after == MMU_C_GUARD_AFTER);
  assert(mmu_fixed_outer(&e) == 42 && mmu_fixed_output.value == 42);
  assert(e.ro_address == (uintptr_t)&mmu_fixed_inputs[1]);
  assert(e.rw_address == (uintptr_t)&mmu_fixed_output.value);
  assert(e.local_value[0] == 6 && e.local_value[1] == 7 &&
         e.local_value[2] == 42 && e.written == 42);
  assert(e.local[0] && e.local[1] && e.local[2]);
  assert(e.local[0] != e.local[1] && e.local[1] != e.local[2]);
  assert(!e.pc[0] && !e.sp[0]); // Native calls are not high-PC evidence.
  puts("Fixed component arithmetic and own data references (native): PASS");
  return 0;
}
