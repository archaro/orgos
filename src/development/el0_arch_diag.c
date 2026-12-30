#include "el0_arch_diag.h"
#include "development.h"
#include "el0_diag_owner.h"
#include "syscall.h"
#include "console_output.h"

extern const char el0_arch_faults[];
static el0_context_fault_t fault;

static bool create(unsigned int slot, unsigned int test) {
  return el0_context_create_arch_fixture(slot,development_application(),test,
      diagnostic_created(slot)) == PROCESS_OK &&
      el0_context_launch(diagnostic_reference(slot)) == PROCESS_OK;
}
static bool resume(unsigned int slot) {
  el0_context_info_t info;
  return syscall_resume(diagnostic_reference(slot)) &&
      el0_context_get_info(slot,&info) && !info.kernel_failures &&
      el0_context_info_switch_valid(&info) && el0_arch_kernel_tp_zero();
}
static bool completed(unsigned int slot) {
  el0_context_info_t info;
  return el0_context_get_info(slot,&info) &&
      info.completion_reason == EL0_COMPLETION_APPLICATION_EXIT &&
      info.exit_status == 0;
}
bool development_arch_contexts(void) {
  bool pass = el0_arch_kernel_tp_zero();
  // Two complete runs deliberately reuse the same slots and allocator pages.
  // The EL0 payload checks fresh TP/TPRO=0, per-slot patterns, and exclusives.
  for (unsigned int round=0; pass && round<2; round++) {
    pass = create(0,0) && create(1,0);
    for (unsigned int step=0; pass && step<6; step++)
      pass = resume(0) && resume(1);
    pass = pass && completed(0) && completed(1);
    console_printf("Thread pointers/interleaved execution/reuse/exclusives %u: %s\n",
        round,pass ? "PASS" : "FAIL");
    if (!pass || !diagnostic_retire(0) || !diagnostic_retire(1)) return false;
  }
  // Keep an independent yielded peer with a nonzero TP throughout faults.
  pass = pass && create(1,0) && resume(1) && resume(1);
  uint64_t peer_tp=0;
  pass = pass && el0_context_arch_tp(diagnostic_reference(1),&peer_tp) && peer_tp;
  const char *const names[EL0_ARCH_FAULT_COUNT] = {
    "FP", "SIMD", "FPCR", "FPSR", "DAIF", "physical counter",
    "virtual counter", "frequency", "physical timer", "PMU", "debug DCC",
    "read-only thread pointer"};
  for (unsigned int test=0; pass && test<EL0_ARCH_FAULT_COUNT; test++) {
    uint64_t tp=0, unchanged=0;
    pass = create(0,test+1) && resume(0) &&
        el0_context_get_fault(diagnostic_reference(0),&fault) &&
        fault.evidence.captured && fault.evidence.finalized &&
        fault.evidence.continuation_valid &&
        fault.evidence.process.instance == diagnostic_reference(0).instance &&
        fault.evidence.process.slot == 0 &&
        fault.frame.elr == (uintptr_t)el0_arch_faults + test*16 + 8 &&
        ((fault.frame.esr >> 26) & 0x3f) ==
            (test<4 ? 7U : test==11 ? 0U : 0x18U) &&
        el0_context_arch_tp(diagnostic_reference(0),&tp) &&
        tp == EL0_ARCH_FAULT_TP &&
        el0_context_arch_tp(diagnostic_reference(1),&unchanged) && unchanged == peer_tp;
    console_printf("EL0 prohibited %s containment: %s\n",names[test],
        pass ? "PASS" : "FAIL");
    if (!pass || !diagnostic_retire(0)) return false;
  }
  for (unsigned int step=0; pass && step<4; step++) pass = resume(1);
  pass = pass && completed(1) && diagnostic_retire(1);
  console_printf("Architectural process state/access policy: %s\n",pass ? "PASS" : "FAIL");
  return pass;
}
