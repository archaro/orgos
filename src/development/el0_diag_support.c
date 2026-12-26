#include "process_limits.h"
#include "el0_diag_support.h"
#include "el0_test.h"

bool el0_diag_same_context(const el0_context_info_t *a,
    const el0_context_info_t *b) {
  return a->state == b->state && a->workload == b->workload &&
      a->lifetime == b->lifetime && a->termination == b->termination &&
      a->reclamation == b->reclamation &&
      a->completion_reason == b->completion_reason &&
      a->exit_status == b->exit_status &&
      a->physical_data == b->physical_data && a->instance == b->instance &&
      a->resumptions == b->resumptions && a->yields == b->yields &&
      a->result == b->result && a->kernel_failures == b->kernel_failures &&
      a->expected_daif == b->expected_daif &&
      a->virtual_stack == b->virtual_stack &&
      a->physical_stack == b->physical_stack &&
      a->address_space_root == b->address_space_root &&
      a->entered_root == b->entered_root &&
      a->trapped_root == b->trapped_root &&
      a->restored_root == b->restored_root &&
      a->address_space_ok == b->address_space_ok &&
      a->space_allocated == b->space_allocated &&
      a->space_corrupt == b->space_corrupt &&
      a->stack_mapping.read_physical == b->stack_mapping.read_physical &&
      a->stack_mapping.write_physical == b->stack_mapping.write_physical &&
      a->stack_mapping.checked == b->stack_mapping.checked &&
      a->stack_mapping.valid == b->stack_mapping.valid;
}

bool el0_diag_same_mappings(const mmu_info_t *a, const mmu_info_t *b) {
  return a->ttbr0 == b->ttbr0 && a->ttbr1 == b->ttbr1 &&
      a->tcr == b->tcr && a->mair == b->mair && a->sctlr == b->sctlr;
}

bool el0_diag_idle_ready(void) {
  const mmu_address_space_t *idle = mmu_kernel_address_space();
  return !el0_test_active() && mmu_enabled() &&
      mmu_user_mappings_ready() && idle &&
      mmu_current_root() == idle->root_physical;
}

bool el0_diag_contexts_empty(void) {
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    el0_context_info_t info;
    if (!el0_context_get_info(id, &info) || info.state != EL0_CONTEXT_EMPTY)
      return false;
  }
  return true;
}
