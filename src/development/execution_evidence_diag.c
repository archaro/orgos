#include "el0_diag_owner.h"
#include "el0_diag_support.h"
#include "development_procedures.h"
#include "console_output.h"

extern const char el0_evidence_branch[], el0_evidence_bad_stack[];
static el0_context_fault_t retained;

void development_evidence_faults(void) {
  if (!el0_diag_idle_ready() || !el0_diag_contexts_empty()) {
    console_puts("Invalid-address evidence REFUSED: idle/EMPTY required.\n");
    return;
  }
  bool pass = true;
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    const user_space_t *s = mmu_context_user_space(id);
    for (unsigned int test = 0; pass && test < 4; test++) {
      vaddr_t target = test == 0 ? 0x810000000ULL : test == 1 ?
          s->diagnostic.range.start + 1 : s->image->stack.start;
      exception_frame_t initial = {
        .elr = (uintptr_t)(test == 3 ? el0_evidence_bad_stack :
            el0_evidence_branch),
        .sp = s->image->stack.end, .sp_el0 = s->image->stack.end};
      initial.x[0] = target;
      bool owned = el0_context_start(diagnostic_reference(id), &initial,
          diagnostic_created(id));
      process_ref_t original = diagnostic_reference(id);
      pass &= owned && el0_context_resume(original) &&
          el0_context_get_fault(original, &retained);
      if (pass) {
        const execution_evidence_t *e = &retained.evidence;
        pass &= e->owner == EXECUTION_OWNER_PROCESS &&
            e->process.slot == id && e->process.instance == original.instance &&
            e->entry == 1 && e->captured && e->finalized &&
            e->continuation_valid && e->stack_mapping_valid &&
            e->stack_valid == (test != 3) &&
            e->instruction.valid == (test == 3) &&
            (test == 3 ? retained.frame.sp == 3 : retained.frame.elr == target);
      }
      if (owned) pass &= diagnostic_reset(id);
      el0_context_fault_t absent;
      pass &= !el0_context_get_fault(original, &absent);
      console_printf("Invalid-address evidence slot %u case %u: %s\n",
          id, test, pass ? "PASS" : "FAIL");
    }
  }
  console_printf("Invalid PC/SP containment and evidence: %s\n",
      pass ? "PASS" : "FAIL");
}
