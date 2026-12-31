// Existing process/CPU boundary plus actual timer owner and accounting.
#include "process_memory_model.inc"
#include "scheduler.h"
#include "../src/syscall.h"
#include "ipc.h"
#include "application_authority.h"

bool ipc_call(unsigned int caller,const uint64_t args[6],ipc_result_t *result) {
  (void)caller; (void)args;
  native_counter+=50000; // Synchronous service must not count as EL0 execution.
  *result=(ipc_result_t){SYSCALL_OK,0}; return true;
}
static execution_watchdog_info_t timer(void) {
  execution_watchdog_info_t i; execution_watchdog_read(&i); return i;
}
static void arm(execution_account_t *a,uint64_t instance,uint64_t entry) {
  native_irq_enabled=false;
  assert(execution_watchdog_arm(0,instance,entry,a));
}
static execution_watchdog_event_t irq(execution_account_t *a,uint64_t elapsed) {
  native_counter+=elapsed;
  exception_frame_t f={.vector=9};
  execution_watchdog_irq(&f);
  execution_watchdog_event_t e;
  assert(execution_watchdog_take(&e) && !execution_watchdog_take(&e));
  assert(execution_account_charge(a,&e,false));
  return e;
}
static void accounting(void) {
  native_frequency=19200019;
  assert(execution_watchdog_init());
  assert(timer().quantum_ticks==19201 && timer().budget_ticks==192001);
  native_frequency=1000000;
  assert(execution_watchdog_init());
  execution_account_t a;
  execution_account_init(&a,EXECUTION_ORDINARY);
  arm(&a,1,1);
  native_counter=999;
  exception_frame_t f={.vector=9};
  execution_watchdog_irq(&f);
  execution_watchdog_event_t e;
  assert(!execution_watchdog_take(&e) && timer().execution.armed);
  native_control=5; // Comparator token alone is insufficient before deadline.
  execution_watchdog_irq(&f);
  assert(!execution_watchdog_take(&e) && timer().execution.armed);
  native_control=1;
  e=irq(&a,1);
  assert(e.reason==EXECUTION_QUANTUM && a.ticks==1000 && a.preemptions==1 && !a.timeouts);
  native_counter+=1000000; // Foreground and other-process time is excluded.
  arm(&a,1,2); e=irq(&a,25000);
  assert(e.reason==EXECUTION_QUANTUM && a.ticks==26000 && !a.timeouts);

  execution_account_init(&a,EXECUTION_SUPERVISED);
  for (uint64_t n=1;n<=10;n++) {
    native_counter+=50000;
    arm(&a,2,n); e=irq(&a,1000);
    assert(e.reason==(n==10 ? EXECUTION_FATAL : EXECUTION_QUANTUM));
    assert(a.remaining==10000-n*1000 && a.ticks==n*1000);
  }
  assert(a.preemptions==9 && a.timeouts==1 && timer().timeouts==1);
  execution_account_init(&a,EXECUTION_SUPERVISED);
  arm(&a,3,1); e=irq(&a,12000); // Late delivery consumes actual elapsed ticks.
  assert(e.reason==EXECUTION_FATAL && a.ticks==12000 && !a.remaining);
  for (unsigned int late=0;late<2;late++) {
    execution_account_init(&a,EXECUTION_SUPERVISED);
    a.remaining=1000;
    arm(&a,4+late,1); native_counter+=999+late;
    assert(execution_watchdog_finish(0,4+late,1,&e));
    assert(execution_account_charge(&a,&e,true));
    assert(e.reason==(late ? EXECUTION_FATAL : EXECUTION_RETURN));
    assert(a.remaining==(late ? 0U : 10000U) && !e.irq_at);
  }
  execution_account_init(&a,EXECUTION_FATAL_DIAGNOSTIC);
  for (uint64_t n=1;n<=2;n++) {
    arm(&a,6,n); native_counter+=9000;
    assert(execution_watchdog_finish(0,6,n,&e) && e.reason==EXECUTION_RETURN);
    assert(execution_account_charge(&a,&e,false) && a.remaining==1000);
  }
  assert(a.ticks==18000 && !a.timeouts);
  arm(&a,6,3); e=irq(&a,10000); assert(e.reason==EXECUTION_FATAL);

  execution_account_init(&a,EXECUTION_ORDINARY);
  arm(&a,7,1); native_counter+=1000; execution_watchdog_irq(&f);
  execution_account_t replacement; execution_account_init(&replacement,EXECUTION_ORDINARY);
  arm(&replacement,8,1); // A replacement arming discards an unconsumed old event.
  execution_watchdog_leave(0,7,1);
  assert(!execution_watchdog_take(&e) && timer().execution.armed && !replacement.ticks);
  execution_watchdog_irq(&f); // Stale old token cannot stop the fresh deadline.
  assert(timer().execution.armed && !execution_watchdog_take(&e));
  f.vector=5; f.spsr=5; native_counter+=1000;
  execution_watchdog_irq(&f);
  assert(!timer().execution.armed && !execution_watchdog_take(&e) && !replacement.ticks);
  native_counter=UINT64_MAX-500;
  assert(!execution_watchdog_arm(0,9,1,&replacement));
  native_counter=0; native_irq_enabled=true;
  assert(execution_watchdog_init());
}
static scheduler_result_t dispatch(void) {
  uint64_t before=native_entries;
  scheduler_result_t r=scheduler_step();
  assert(r.state==SCHEDULER_DISPATCHED && native_entries==before+1);
  return r;
}
static void processes(void) {
  native_process_setup(); native_entry_enabled=true;
  process_ref_t p[2];
  for (unsigned int n=0;n<2;n++) {
    assert(el0_context_create_application(n,test_application(),&p[n])==PROCESS_OK &&
        el0_context_launch(p[n])==PROCESS_OK);
    assert(!el0_context_set_execution_policy(p[n],EXECUTION_SUPERVISED));
  }
  assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,p[0]));
  native_preempt_entry=true; native_entry_ticks=1000;
  native_user_tp_written=UINT64_C(0xfedcba9876543210);
  for (unsigned int turn=0;turn<50;turn++) {
    scheduler_result_t r=dispatch();
    el0_context_info_t i; exception_frame_t saved;
    assert(el0_context_get_info(r.process.slot,&i) && i.lifetime==EL0_INSTANCE_LIVE &&
        i.state==EL0_CONTEXT_YIELDED && !i.execution.timeouts && !i.kernel_failures &&
        i.execution.preemptions==i.resumptions && i.execution.ticks==1000*i.resumptions);
    assert(el0_context_get_frame(r.process.slot,&saved) &&
        !memcmp(&saved,&native_trap_frame,sizeof(saved)));
    assert(application_authority_held(APPLICATION_GRANT_OBSERVATION,p[0]));
  }
  assert(native_retire(p[1]));
  process_ref_t old=p[1];
  assert(el0_context_create_application(1,test_application(),&p[1])==PROCESS_OK &&
      p[1].instance!=old.instance &&
      el0_context_set_execution_policy(p[1],EXECUTION_SUPERVISED) &&
      el0_context_launch(p[1])==PROCESS_OK);
  el0_context_info_t i;
  assert(el0_context_get_info(1,&i) && !i.execution.ticks && !i.execution.preemptions &&
      i.execution.remaining==10000);
  // Stop on the ninth supervised quantum; a timely SVC replenishes the budget.
  for (unsigned int turn=0;turn<20 && i.execution.preemptions<9;turn++) {
    dispatch(); assert(el0_context_get_info(1,&i));
  }
  assert(i.execution.preemptions==9);
  native_preempt_entry=false; native_entry_ticks=500;
  native_syscall_operation=SYSCALL_IPC_CALL;
  assert(syscall_resume(p[1]) && el0_context_get_info(1,&i) &&
      i.execution.remaining==10000 && i.execution.ticks==9500);
  native_syscall_operation=SYSCALL_NOP;
  native_preempt_entry=true; native_entry_ticks=1000;
  for (unsigned int turn=0;turn<20 && i.execution.preemptions<18;turn++) {
    dispatch(); assert(el0_context_get_info(1,&i));
  }
  assert(i.execution.preemptions==18);
  // SVC at the fatal deadline loses, without fabricating an IRQ syndrome.
  native_preempt_entry=false;
  assert(syscall_resume(p[1]) && el0_context_get_info(1,&i) &&
      i.lifetime==EL0_INSTANCE_TERMINATED && i.execution.timeouts==1 && !i.execution.remaining);
  el0_context_timeout_t timeout;
  assert(el0_context_get_timeout(p[1],&timeout) && timeout.interrupted.vector==8 &&
      !timeout.execution.irq_at && timeout.execution.reason==EXECUTION_FATAL &&
      timeout.evidence.finalized && timeout.evidence.continuation_valid);
  process_ref_t retired=p[1];
  assert(native_retire(p[1]) &&
      el0_context_create_application(1,test_application(),&p[1])==PROCESS_OK &&
      el0_context_set_execution_policy(p[1],EXECUTION_SUPERVISED) &&
      el0_context_launch(p[1])==PROCESS_OK && p[1].instance!=retired.instance);
  el0_context_timeout_t fresh;
  assert(!el0_context_get_timeout(p[1],&fresh) && !el0_context_get_timeout(retired,&fresh));
  native_preempt_entry=true;
  for (unsigned int turn=0;turn<24;turn++) {
    dispatch(); assert(el0_context_get_info(1,&i));
    if (i.lifetime==EL0_INSTANCE_TERMINATED) break;
  }
  assert(i.lifetime==EL0_INSTANCE_TERMINATED && i.execution.preemptions==9 && i.execution.timeouts==1 &&
      el0_context_get_timeout(p[1],&fresh) && fresh.interrupted.vector==9 &&
      fresh.execution.reason==EXECUTION_FATAL && fresh.evidence.continuation_valid &&
      fresh.evidence.process.instance==p[1].instance &&
      timeout.evidence.process.instance==retired.instance);
  assert(native_retire(p[1]) && native_retire(p[0]));
}
int main(void) {
  assert(application_catalogue_init()); accounting(); processes();
  puts("Policies, elapsed charging, races, stale tokens, resumable frames and reuse PASS");
}
