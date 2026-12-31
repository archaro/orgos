// Development application fixtures obey the ordinary launch gate. Dedicated
// architectural workloads keep their separate trusted READY contract.
#include "process_memory_model.inc"
#include "el0_context_policy.h"
#include "execution_watchdog_diag.h"

el0_context_trap_t el0_context_classify_svc(el0_workload_t workload,
    const exception_frame_t *frame) {
  (void)workload; (void)frame; abort(); // No diagnostic payload executes here.
}
int main(void) {
  assert(application_catalogue_init()); mappings(); mapping_release();
  extern char __el0_text_start[];
  exception_frame_t frame={.elr=(uintptr_t)__el0_text_start,
      .sp=EL0_STACK_TOP,.sp_el0=EL0_STACK_TOP};
  process_ref_t diagnostic,p;
  assert(el0_context_create_diagnostic(0,test_application(),&frame,&diagnostic)==PROCESS_OK);
  el0_context_info_t before,after;
  assert(el0_context_get_info(0,&before) && before.state==EL0_CONTEXT_READY);
  process_ref_t candidate;
  assert(el0_context_dispatch_candidate(0,&candidate)==EL0_DISPATCH_SKIP);
  assert(el0_context_launch(diagnostic)==PROCESS_REJECTED &&
      !el0_context_preparation_ready(diagnostic));
  assert(el0_context_get_info(0,&after) && !memcmp(&before,&after,sizeof(after)));
  assert(native_retire(diagnostic));
  for (unsigned int fixture=0;fixture<4;fixture++) {
    process_result_t result=fixture==0 ? el0_context_create_application(0,test_application(),&p) :
        fixture==1 ? el0_context_create_watchdog_fixture(0,test_application(),&p) :
        fixture==2 ? el0_context_create_console_fault_fixture(0,test_application(),&p) :
        el0_context_create_console_completion_fixture(0,test_application(),&p);
    assert(result==PROCESS_OK && el0_context_get_info(0,&before) &&
        before.state==EL0_CONTEXT_STAGED && !before.resumptions &&
        !el0_context_resume(p) && !mmu_activate_process_space(p));
    assert(el0_context_dispatch_candidate(0,&candidate)==EL0_DISPATCH_SKIP);
    native_diagnostic_active=true;
    assert(el0_context_launch(p)==PROCESS_REJECTED);
    native_diagnostic_active=false;
    assert(el0_context_launch(p)==PROCESS_OK && el0_context_get_info(0,&after) &&
        after.state==EL0_CONTEXT_READY && !after.resumptions);
    assert(el0_context_dispatch_candidate(0,&candidate)==EL0_DISPATCH_READY &&
        candidate.slot==p.slot && candidate.instance==p.instance);
    assert(native_retire(p));
  }
  native_accounting_expect(0,0,0,0);
  puts("Development APPLICATION fixtures staged; DIAGNOSTIC launch rejected PASS");
}
