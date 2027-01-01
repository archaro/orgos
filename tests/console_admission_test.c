// Actual process/factory/grant/terminal/supervisor mechanisms; CPU and UART edges modeled.
#include "process_memory_model.inc"
#include "console_session.h"
#include "console_boot_policy.h"
#include "application_authority.h"
#include "system_authority.h"
#include "usb_hardware_authority.h"
#include "terminal.h"
#include "ipc.h"
#include "syscall.h"

bool uart_try_putc(uint8_t byte) { (void)byte; return true; }
bool ipc_call(unsigned int caller,const uint64_t arguments[6],ipc_result_t *result) {
  (void)caller; (void)arguments;
  *result=(ipc_result_t){SYSCALL_ENOSYS,0}; return true;
}

static console_supervisor_status_t status(void) {
  console_supervisor_status_t s; console_session_status(&s); return s;
}
static process_ref_t process(void) {
  console_supervisor_status_t s=status(); return (process_ref_t){s.context,s.instance};
}
static el0_context_info_t info(void) {
  el0_context_info_t i; assert(el0_context_get_info(process().slot,&i)); return i;
}
static void staged(void) {
  assert(info().state==EL0_CONTEXT_STAGED && !info().resumptions &&
      !status().running_at && !native_entries &&
      status().phase==CONSOLE_PHASE_GRANT);
}
static void grant(process_ref_t p,unsigned int domain) {
  bool ok=false;
  switch (domain) {
    case 0: ok=application_authority_grant(APPLICATION_GRANT_USB_POLICY,p);break;
    case 1: ok=application_authority_grant(APPLICATION_GRANT_OBSERVATION,p);break;
    case 2: ok=system_irq_authority_grant(p);break;
    case 3: ok=system_audit_authority_grant(p);break;
    case 4: ok=application_authority_grant(APPLICATION_GRANT_MIDI_POLICY,p);break;
    case 5: ok=system_msi_authority_grant(p);break;
    case 6: ok=usb_hardware_authority_grant(p);break;
    case 7: ok=application_authority_grant(APPLICATION_GRANT_MIDI_PROVISION,p);break;
    default: abort();
  }
  assert(ok);
}
static void revoke(process_ref_t p,unsigned int domain) {
  switch (domain) {
    case 0: application_authority_revoke(APPLICATION_GRANT_USB_POLICY,p.slot,p.instance);break;
    case 1: application_authority_revoke(APPLICATION_GRANT_OBSERVATION,p.slot,p.instance);break;
    case 2: system_authority_revoke(p.slot,p.instance);break;
    case 3: application_authority_revoke(APPLICATION_GRANT_MIDI_POLICY,p.slot,p.instance);break;
    case 4: usb_hardware_authority_revoke(p.slot,p.instance);break;
    case 5: application_authority_revoke(APPLICATION_GRANT_MIDI_PROVISION,p.slot,p.instance);break;
    default: abort();
  }
}
static void degraded(console_degraded_t reason) {
  assert(status().phase==CONSOLE_PHASE_DEGRADED && status().degraded==reason &&
      !status().running_at && !native_entries &&
      info().lifetime==EL0_INSTANCE_TERMINATED && !info().resumptions);
  console_supervisor_previous_t previous;
  assert(console_session_previous(&previous) &&
      previous.outcome==CONSOLE_OUTCOME_BOOTSTRAP && !previous.running_at &&
      !previous.exit_valid && !previous.fault_valid && !previous.timeout_valid);
  native_rx_empty=true; el0_context_reclaim_step();
  console_session_step(); // Late cleanup never restarts admission.
  assert(status().phase==CONSOLE_PHASE_DEGRADED && status().attempts==1);
}
static scheduler_result_t dispatch(void) {
  uint64_t before=native_entries;
  scheduler_result_t r=scheduler_step();
  assert(native_entries-before<=1 && r.state!=SCHEDULER_KERNEL_FAILED);
  console_session_dispatched(&r);
  return r;
}
static void turn(void) { console_session_step(); dispatch(); }
int main(int argc,char **argv) {
  assert(argc==2 && process_mapping_checks()==0);
  native_now=1000000; native_entry_enabled=true;
  process_ref_t competitor={0};
  if (!strncmp(argv[1],"occupied-",9)) {
    assert(el0_context_create_application(0,test_application(),&competitor)==PROCESS_OK);
    grant(competitor,(unsigned int)strtoul(argv[1]+9,NULL,10));
  }
  console_session_boot(true); console_session_step();
  if (competitor.instance) {
    degraded(CONSOLE_DEGRADED_REQUIRED_GRANT);
    assert(el0_context_live(competitor) && native_retire(competitor));
    return 0;
  }
  staged();
  assert(status().assigned_grants==255 && status().required_grants==255);
  if (!strncmp(argv[1],"revoked-",8)) {
    process_ref_t p=process();
    revoke(p,(unsigned int)strtoul(argv[1]+8,NULL,10));
    terminal_step(); // Handover alone cannot authorize first entry.
    assert(status().assigned_grants==255);
    console_session_step(); degraded(CONSOLE_DEGRADED_REQUIRED_GRANT);
  } else if (!strcmp(argv[1],"handover")) {
    native_rx_empty=false;
    for (unsigned int n=0;n<3;n++) {
      el0_context_reclaim_step(); console_session_step(); staged();
      assert(terminal_get_info().state==TERMINAL_GRANT_PENDING);
    }
    native_now+=CONSOLE_RECOVERY_TIMEOUT_US;
    console_session_step(); degraded(CONSOLE_DEGRADED_HANDOVER_TIMEOUT);
  } else if (!strcmp(argv[1],"late-handover")) {
    native_now+=CONSOLE_RECOVERY_TIMEOUT_US;
    terminal_step(); assert(terminal_get_info().state==TERMINAL_APPLICATION);
    console_session_step(); degraded(CONSOLE_DEGRADED_HANDOVER_TIMEOUT);
  } else if (!strcmp(argv[1],"launch-failure")) {
    terminal_step(); native_irq_enabled=false;
    console_session_step(); native_irq_enabled=true;
    degraded(CONSOLE_DEGRADED_EXECUTION);
    assert(status().last_launch==CONSOLE_SESSION_LAUNCH_FAILED);
  } else if (!strcmp(argv[1],"resume-failure")) {
    terminal_step(); native_translation_available=false;
    console_session_step();
    scheduler_result_t refused=dispatch();
    assert(refused.state==SCHEDULER_PROCESS_FAILED && !refused.entry &&
        !refused.started_at && !refused.ended_at);
    degraded(CONSOLE_DEGRADED_EXECUTION);
    native_translation_available=true;
    process_ref_t peer;
    assert(el0_context_create_application(1,test_application(),&peer)==PROCESS_OK &&
        el0_context_launch(peer)==PROCESS_OK && dispatch().process.instance==peer.instance);
    assert(status().phase==CONSOLE_PHASE_DEGRADED && native_entries==1);
  } else if (!strcmp(argv[1],"short-loop") || !strcmp(argv[1],"unexpected-loop")) {
    bool unexpected=!strcmp(argv[1],"unexpected-loop");
    for (unsigned int round=0;round<3;round++) {
      terminal_step();
      native_syscall_operation=unexpected ? SYSCALL_NOP : SYSCALL_EXIT;
      native_syscall_argument=0;
      turn();
      if (unexpected) {
        native_now+=2000000;
        native_syscall_operation=SYSCALL_EXIT;native_syscall_argument=1;
        turn();
      }
      if (round==2) break;
      assert(status().phase==CONSOLE_PHASE_RECLAIM);
      el0_context_reclaim_step();console_session_step();
      assert(status().phase==CONSOLE_PHASE_PACE);
      native_now+=CONSOLE_RESTART_DELAY_US;
      console_session_step();console_session_step();
      assert(info().state==EL0_CONTEXT_STAGED && !info().resumptions);
    }
    assert(status().phase==CONSOLE_PHASE_DEGRADED && status().attempts==3 &&
        status().replacements==2 && status().terminations==3 &&
        status().degraded==(unexpected ? CONSOLE_DEGRADED_UNEXPECTED_LIMIT :
            CONSOLE_DEGRADED_SHORT_LOOP));
  } else if (!strcmp(argv[1],"cleanup-timeout")) {
    terminal_step();turn();native_now+=2000000;
    native_syscall_operation=SYSCALL_EXIT;native_rx_empty=false;
    turn();assert(status().phase==CONSOLE_PHASE_RECLAIM);
    native_now+=CONSOLE_RECOVERY_TIMEOUT_US;console_session_step();
    assert(status().phase==CONSOLE_PHASE_DEGRADED &&
        status().degraded==CONSOLE_DEGRADED_CLEANUP_TIMEOUT &&
        info().reclamation==INSTANCE_RECLAIM_PENDING);
    native_rx_empty=true;el0_context_reclaim_step();console_session_step();
    assert(status().phase==CONSOLE_PHASE_DEGRADED && status().attempts==1 &&
        el0_context_associated(process()));
  } else if (!strcmp(argv[1],"sleep")) {
    terminal_step();
    uint64_t entered_at=native_now, due=timer_uptime_us()+CONSOLE_RECOVERY_TIMEOUT_US+1000000;
    native_syscall_operation=SYSCALL_SLEEP_UNTIL; native_syscall_argument=due;
    turn();
    execution_account_t before=info().execution;
    assert(info().state==EL0_CONTEXT_BLOCKED && status().phase==CONSOLE_PHASE_EXECUTE &&
        status().running_at==entered_at && native_entries==1);
    native_now=due-1; native_counter+=20000000;
    el0_context_reclaim_step(); console_session_step();
    assert(el0_context_deadlines_step() && scheduler_step().state==SCHEDULER_IDLE &&
        status().phase==CONSOLE_PHASE_EXECUTE && info().state==EL0_CONTEXT_BLOCKED &&
        terminal_get_info().state==TERMINAL_APPLICATION &&
        application_authority_held(APPLICATION_GRANT_OBSERVATION,process()) &&
        usb_hardware_authority_live(process().slot,process().instance));
    native_now=due;
    assert(el0_context_deadlines_step());
    el0_context_info_t woke=info();
    assert(woke.state==EL0_CONTEXT_YIELDED && !memcmp(&before,&woke.execution,sizeof(before)));
    native_syscall_operation=SYSCALL_NOP; native_syscall_argument=0;
    turn();
    assert(native_entries==2 && status().phase==CONSOLE_PHASE_EXECUTE &&
        status().running_at==entered_at && !info().execution.timeouts);
  } else if (!strcmp(argv[1],"success")) {
    terminal_step(); staged();
    console_session_step();
    // Launch completes once, independently of first execution. Delayed READY
    // and then YIELDED observations never repeat launch or fail supervision.
    assert(!native_entries && !status().running_at &&
        info().state==EL0_CONTEXT_READY && status().phase==CONSOLE_PHASE_EXECUTE);
    native_now+=CONSOLE_RECOVERY_TIMEOUT_US+1;
    for (unsigned int n=0;n<3;n++) console_session_step();
    assert(!native_entries && !status().running_at && info().state==EL0_CONTEXT_READY);
    uint64_t entered_at=native_now;
    dispatch();
    assert(native_entries==1 && info().resumptions==1 &&
        status().running_at==entered_at && status().phase==CONSOLE_PHASE_EXECUTE);
    for (unsigned int n=0;n<3;n++) console_session_step();
    assert(native_entries==1 && info().state==EL0_CONTEXT_YIELDED);
    process_ref_t first=process();
    native_now+=2000000;
    native_syscall_operation=SYSCALL_EXIT;
    native_syscall_argument=64;
    turn();
    assert(status().phase==CONSOLE_PHASE_RECLAIM);
    console_supervisor_previous_t previous;
    assert(console_session_previous(&previous) && previous.outcome==CONSOLE_OUTCOME_RESTART &&
        previous.exit_status==64 && previous.running_at==entered_at &&
        previous.ended_at==native_now);
    el0_context_reclaim_step(); console_session_step();
    assert(status().phase==CONSOLE_PHASE_PACE);
    native_now+=CONSOLE_RESTART_DELAY_US-1; console_session_step();
    assert(status().phase==CONSOLE_PHASE_PACE);
    native_now++; console_session_step(); console_session_step();
    assert(process().instance!=first.instance && info().state==EL0_CONTEXT_STAGED &&
        !info().resumptions && !status().running_at);
    // A replacement bootstrap failure must preserve the previously executed outcome.
    application_authority_revoke(APPLICATION_GRANT_OBSERVATION,process().slot,process().instance);
    console_session_step();
    assert(status().phase==CONSOLE_PHASE_DEGRADED && native_entries==2);
    console_supervisor_previous_t retained;
    assert(console_session_previous(&retained) && retained.instance==previous.instance &&
        retained.outcome==previous.outcome && retained.exit_status==64);
  } else abort();
  puts("Console staged admission/preparation/launch/recovery PASS");
}
