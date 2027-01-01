// Actual process, claim, scheduler, grants and resource owners; existing CPU edges.
#include "process_memory_model.inc"
#include "../src/syscall.h"
#include "scheduler.h"
#include "sleep_deadline.h"
#include "application_authority.h"
#include "usb_hardware_authority.h"
#include "system_authority.h"
#include "terminal.h"
#include "ipc_internal.h"
#include <orgos/system.h>
#include <orgos/ipc.h>

bool ipc_call(unsigned int caller,const uint64_t args[6],ipc_result_t *result) {
  (void)caller; (void)args; *result=(ipc_result_t){SYSCALL_ENOSYS,0}; return true;
}
orgos_ipc_result_t orgos_ipc_call(uint64_t endpoint,uint64_t operation,
    const void *request,size_t length,void *reply,size_t capacity) {
  assert(endpoint==IPC_ENDPOINT_SYSTEM);
  ipc_result_t r=ipc_process_observation(1,operation,request,length,reply,capacity);
  return (orgos_ipc_result_t){r.status,r.length};
}
// Minimal native port boundary; the MIDI resource/instance tables are real.
midi_status_t midi_port_get_info(unsigned int id,midi_port_info_t *info) {
  assert(native_midi_backend && id==0);
  *info=(midi_port_info_t){.id=0,.key={.direction=MIDI_PORT_IN},
      .state=MIDI_PORT_BOUND,.generation=7,.definition_serial=1};
  return MIDI_STATUS_OK;
}
bool midi_port_definition_retain(unsigned int id,uint32_t serial) {
  assert(native_midi_backend && id==0 && serial==1);
  native_midi_references++; return true;
}
midi_status_t midi_port_open(unsigned int id,midi_port_handle_t *h) {
  assert(native_midi_backend && id==0);
  *h=(midi_port_handle_t){.active=true,.port=0,.definition_serial=1,.generation=7,
      .open_token=1,.direction=MIDI_PORT_IN};
  return MIDI_STATUS_OK;
}
static el0_context_info_t info(process_ref_t p) {
  el0_context_info_t i; assert(el0_context_get_info(p.slot,&i) && i.instance==p.instance); return i;
}
static exception_frame_t frame(process_ref_t p) {
  exception_frame_t f; assert(el0_context_get_frame(p.slot,&f)); return f;
}
static void uptime(uint64_t us) { native_now=native_boot_time+us; }
static void arguments(uint64_t op,uint64_t arg) {
  native_preempt_entry=false; native_entry_ticks=7;
  native_syscall_operation=op; native_syscall_argument=arg;
  native_arguments_override=true; memset(native_arguments_tail,0,sizeof(native_arguments_tail));
}
static void request(process_ref_t p,uint64_t op,uint64_t arg) {
  arguments(op,arg); assert(syscall_resume(p) && el0_context_foreground_quiescent());
}
static void wait_request(process_ref_t p,uint64_t events,uint64_t resource,uint64_t deadline) {
  arguments(SYSCALL_WAIT,events);
  native_arguments_tail[0]=resource; native_arguments_tail[1]=deadline;
  assert(syscall_resume(p) && el0_context_foreground_quiescent());
}
static void event_waits(process_ref_t p,uint64_t resource) {
  uint64_t now=timer_uptime_us(), blocks=info(p).wait_blocks;
  wait_request(p,0,0,0); assert(frame(p).x[0]==(uint64_t)SYSCALL_EINVAL);
  wait_request(p,SYSCALL_WAIT_DEADLINE,0,0);
  assert(!frame(p).x[0] && frame(p).x[1]==SYSCALL_WAIT_DEADLINE && !info(p).wait_blocks);
  wait_request(p,8,0,0); assert(frame(p).x[0]==(uint64_t)SYSCALL_EINVAL);
  wait_request(p,SYSCALL_WAIT_TERMINAL,resource,0);
  assert(frame(p).x[0]==(uint64_t)SYSCALL_EINVAL);
  wait_request(p,SYSCALL_WAIT_TERMINAL,0,1);
  assert(frame(p).x[0]==(uint64_t)SYSCALL_EINVAL);
  wait_request(p,SYSCALL_WAIT_MIDI,UINT64_MAX,0);
  assert(frame(p).x[0]==(uint64_t)SYSCALL_EINVAL);
  wait_request(p,SYSCALL_WAIT_DEADLINE,0,now+SYSCALL_SLEEP_MAX_US+1ULL);
  assert(frame(p).x[0]==(uint64_t)SYSCALL_EINVAL);
  arguments(SYSCALL_WAIT,SYSCALL_WAIT_DEADLINE);
  native_arguments_tail[2]=1;
  assert(syscall_resume(p) && frame(p).x[0]==(uint64_t)SYSCALL_EINVAL);
  native_rx_ready=true;
  wait_request(p,SYSCALL_WAIT_TERMINAL|SYSCALL_WAIT_DEADLINE,0,now);
  assert(!frame(p).x[0] && frame(p).x[1]==(SYSCALL_WAIT_TERMINAL|SYSCALL_WAIT_DEADLINE) &&
      native_rx_ready && info(p).wait_blocks==blocks);
  native_rx_ready=false; native_rx_checks=0; native_rx_arrival_check=2;
  wait_request(p,SYSCALL_WAIT_TERMINAL,0,0); // IRQ publication during enrolment.
  assert(info(p).state==EL0_CONTEXT_YIELDED && frame(p).x[1]==SYSCALL_WAIT_TERMINAL &&
      info(p).wait_blocks==blocks+1 && native_rx_ready);
  native_rx_arrival_check=0; native_rx_ready=false;
  wait_request(p,SYSCALL_WAIT_TERMINAL|SYSCALL_WAIT_MIDI,resource,0);
  exception_frame_t expected=frame(p);
  execution_account_t before=info(p).execution;
  assert(info(p).state==EL0_CONTEXT_BLOCKED && !el0_context_syscall_owned(p.slot) &&
      info(p).wait_kind==EL0_WAIT_EVENTS && el0_context_idle_delay_us(1000)==1000);
  uptime(now+10000000); native_counter+=1000000;
  assert(el0_context_deadlines_step() && info(p).state==EL0_CONTEXT_BLOCKED);
  native_rx_ready=true; native_midi_readable=MIDI_STATUS_OK;
  assert(!el0_context_idle_delay_us(1000) && el0_context_deadlines_step());
  expected.x[0]=SYSCALL_OK; expected.x[1]=SYSCALL_WAIT_TERMINAL|SYSCALL_WAIT_MIDI;
  exception_frame_t returned=frame(p); el0_context_info_t woke=info(p);
  assert(!memcmp(&expected,&returned,sizeof(expected)) &&
      !memcmp(&before,&woke.execution,sizeof(before)) && native_rx_ready);
  native_rx_ready=false; native_midi_readable=MIDI_STATUS_EMPTY;
  wait_request(p,SYSCALL_WAIT_MIDI|SYSCALL_WAIT_DEADLINE,resource,timer_uptime_us()+10);
  uptime(timer_uptime_us()+10); native_midi_readable=MIDI_STATUS_DISCONNECTED;
  assert(el0_context_deadlines_step() && frame(p).x[1]==
      (SYSCALL_WAIT_MIDI_FAILED|SYSCALL_WAIT_DEADLINE));
  native_midi_readable=MIDI_STATUS_EMPTY;
  wait_request(p,SYSCALL_WAIT_TERMINAL,0,0);
  terminal_instance_revoke(p.slot,p.instance);
  assert(el0_context_deadlines_step() && frame(p).x[1]==SYSCALL_WAIT_TERMINAL_LOST);
  wait_request(p,SYSCALL_WAIT_TERMINAL,0,0);
  assert(frame(p).x[0]==(uint64_t)SYSCALL_EACCES);
  terminal_step(); assert(terminal_get_info().state==TERMINAL_KERNEL);
  assert(terminal_request_grant(p)); terminal_step();
  uptime(now);
}
static void blocked(process_ref_t p,uint64_t deadline) {
  el0_context_info_t i=info(p);
  assert(i.state==EL0_CONTEXT_BLOCKED && i.lifetime==EL0_INSTANCE_LIVE &&
      i.wait_kind==EL0_WAIT_DEADLINE && i.wait_deadline==deadline &&
      el0_context_live(p) && el0_context_owned_live(p) &&
      !el0_context_user_memory_ready(p.slot) && !el0_context_memory_space(p.slot) &&
      !el0_context_resume(p) && !mmu_activate_process_space(p) &&
      !el0_context_syscall_owned(p.slot));
}
int main(void) {
  assert(application_catalogue_init()); native_process_setup(); native_entry_enabled=true;
  native_boot_time=9000000; uptime(1000000);
  assert(sleep_deadline(100,100)==SLEEP_REACHED && sleep_deadline(100,99)==SLEEP_REACHED &&
      sleep_deadline(100,101)==SLEEP_FUTURE &&
      sleep_deadline(100,100+SYSCALL_SLEEP_MAX_US)==SLEEP_FUTURE &&
      sleep_deadline(100,100+SYSCALL_SLEEP_MAX_US+1ULL)==SLEEP_AMBIGUOUS);
  process_ref_t p, peer;
  assert(el0_context_create_application(0,test_application(),&p)==PROCESS_OK &&
      el0_context_set_execution_policy(p,EXECUTION_SUPERVISED) &&
      application_authority_grant(APPLICATION_GRANT_USB_POLICY,p) &&
      application_authority_grant(APPLICATION_GRANT_MIDI_POLICY,p) &&
      usb_hardware_authority_grant(p) && system_irq_authority_grant(p) &&
      terminal_request_grant(p));
  terminal_step(); assert(terminal_get_info().state==TERMINAL_APPLICATION);
  assert(el0_context_launch(p)==PROCESS_OK);
  arguments(SYSCALL_NOP,0);
  assert(el0_context_resume(p));
  el0_syscall_request_t call;
  assert(el0_context_syscall_begin(0,&call));
  native_midi_backend=true;
  midi_resource_result_t resource;
  assert(midi_resources_open(0,0,1,7,&resource)==MIDI_RESOURCE_OK && resource.id &&
      native_midi_references==1 && el0_context_syscall_complete(0,0,0));
  event_waits(p,resource.id);
  native_preempt_entry=true; native_entry_ticks=1000;
  assert(scheduler_step().state==SCHEDULER_DISPATCHED);
  native_user_tp_written=UINT64_C(0xfedcba9876543210);
  uint64_t due=timer_uptime_us()+250;
  request(p,SYSCALL_SLEEP_UNTIL,due); blocked(p,due);
  exception_frame_t suspended=frame(p), expected=suspended;
  execution_account_t account=info(p).execution;
  assert(account.remaining==10000 && el0_context_idle_delay_us(1000)==250);
  // A new peer can be created, launched, granted authority and serviced while
  // the actual sleeper retains neither a claim nor execution-root eligibility.
  assert(el0_context_create_application(1,test_application(),&peer)==PROCESS_OK &&
      application_authority_grant(APPLICATION_GRANT_OBSERVATION,peer) &&
      el0_context_launch(peer)==PROCESS_OK);
  wait_request(peer,SYSCALL_WAIT_MIDI,resource.id,0);
  assert(frame(peer).x[0]==(uint64_t)SYSCALL_EACCES);
  wait_request(peer,SYSCALL_WAIT_TERMINAL,0,0);
  assert(frame(peer).x[0]==(uint64_t)SYSCALL_EACCES);
  uptime(due-1); native_counter+=1000000;
  assert(el0_context_deadlines_step()); blocked(p,due);
  assert(el0_context_idle_delay_us(1000)==1);
  arguments(SYSCALL_NOP,0); native_user_tp_written=22;
  for (unsigned int n=0;n<2;n++) {
    scheduler_result_t r=scheduler_step(); assert(r.state==SCHEDULER_DISPATCHED && r.process.slot==1);
  }
  el0_context_reclaim_step();
  blocked(p,due);
  assert(native_midi_references==1 && terminal_get_info().state==TERMINAL_APPLICATION &&
      application_authority_held(APPLICATION_GRANT_USB_POLICY,p) &&
      application_authority_held(APPLICATION_GRANT_MIDI_POLICY,p) &&
      system_irq_authority_held(p) && usb_hardware_authority_live(0,p.instance));
  arguments(SYSCALL_NOP,0);
  assert(el0_context_resume(peer) && el0_context_syscall_begin(1,&call));
  orgos_system_process_result_t observed=orgos_system_get_process(0,p.instance);
  assert(!observed.call.status && observed.result==IPC_SYSTEM_AVAILABLE &&
      observed.info.state==IPC_SYSTEM_PROCESS_BLOCKED && observed.info.live_application &&
      observed.info.wait_kind==IPC_SYSTEM_WAIT_DEADLINE && observed.info.wait_deadline==due);
  uptime(due);
  assert(el0_context_deadlines_step() && !el0_context_idle_delay_us(1000));
  blocked(p,due); // Existing peer claim defers reconciliation.
  assert(el0_context_syscall_complete(1,0,0));
  uint64_t entries=native_entries;
  assert(el0_context_deadlines_step() && native_entries==entries && el0_context_foreground_quiescent());
  el0_context_info_t woke=info(p);
  assert(woke.state==EL0_CONTEXT_YIELDED && !woke.wait_kind && !woke.wait_deadline &&
      !memcmp(&account,&woke.execution,sizeof(account)));
  expected.x[0]=SYSCALL_OK; expected.x[1]=0;
  exception_frame_t returned=frame(p);
  assert(!memcmp(&returned,&expected,sizeof(expected)));
  native_user_tp_written=UINT64_C(0xfedcba9876543210);
  request(p,SYSCALL_NOP,0); assert(native_user_tp_seen==native_user_tp_written);
  request(p,SYSCALL_SLEEP_UNTIL,timer_uptime_us());
  assert(info(p).state==EL0_CONTEXT_YIELDED && !frame(p).x[0]);
  request(p,SYSCALL_SLEEP_UNTIL,timer_uptime_us()-1);
  assert(info(p).state==EL0_CONTEXT_YIELDED && !frame(p).x[0]);
  request(p,SYSCALL_SLEEP_UNTIL,timer_uptime_us()+SYSCALL_SLEEP_MAX_US+1ULL);
  assert(frame(p).x[0]==(uint64_t)SYSCALL_EINVAL && !info(p).wait_kind);
  arguments(SYSCALL_SLEEP_UNTIL,timer_uptime_us()+1000); native_arguments_tail[0]=1;
  assert(syscall_resume(p) && frame(p).x[0]==(uint64_t)SYSCALL_EINVAL && !info(p).wait_kind);
  request(p,SYSCALL_SLEEP_UNTIL,due+100); blocked(p,due+100);
  uptime(due+100); assert(el0_context_deadlines_step());
  request(p,SYSCALL_SLEEP_UNTIL,due+200);
  uptime(due+100); assert(el0_context_deadlines_step()); blocked(p,due+200);
  uptime(due+200); assert(el0_context_deadlines_step());
  wait_request(p,SYSCALL_WAIT_MIDI,resource.id,0);
  assert(info(p).state==EL0_CONTEXT_BLOCKED && info(p).wait_kind==EL0_WAIT_EVENTS);
  // Termination clears the active wait before normal resource reclamation.
  process_ref_t old=p;
  assert(el0_context_terminate(p) && !info(p).wait_kind && !info(p).wait_deadline &&
      !usb_hardware_authority_live(0,p.instance) && native_midi_references==1);
  el0_context_reclaim_step();
  assert(!native_midi_references && terminal_get_info().state==TERMINAL_KERNEL &&
      el0_context_destroy(p)==PROCESS_OK);
  native_midi_backend=false;
  assert(el0_context_create_application(0,test_application(),&p)==PROCESS_OK &&
      p.instance!=old.instance && el0_context_launch(p)==PROCESS_OK);
  request(p,SYSCALL_SLEEP_UNTIL,due+1000);
  uptime(due+200); assert(el0_context_deadlines_step()); blocked(p,due+1000);
  assert(!el0_context_terminate(old)); blocked(p,due+1000);
  request(peer,SYSCALL_SLEEP_UNTIL,due+1000);
  assert(scheduler_step().state==SCHEDULER_IDLE);
  uptime(due+999); assert(el0_context_deadlines_step());
  blocked(p,due+1000); blocked(peer,due+1000);
  uptime(due+1000); entries=native_entries;
  assert(el0_context_deadlines_step() && native_entries==entries &&
      info(p).state==EL0_CONTEXT_YIELDED && info(peer).state==EL0_CONTEXT_YIELDED);
  arguments(SYSCALL_NOP,0);
  scheduler_result_t first=scheduler_step(), second=scheduler_step();
  assert(first.state==SCHEDULER_DISPATCHED && second.state==SCHEDULER_DISPATCHED &&
      first.process.slot!=second.process.slot);
  // Uptime rollover is independent of raw-clock and execution-counter origins.
  native_boot_time=5000; uptime(UINT64_MAX-100);
  request(p,SYSCALL_SLEEP_UNTIL,0); blocked(p,0);
  assert(el0_context_idle_delay_us(1000)==101);
  uptime(UINT64_MAX); assert(el0_context_deadlines_step()); blocked(p,0);
  assert(el0_context_idle_delay_us(1000)==1);
  uptime(0); assert(el0_context_deadlines_step() && info(p).state==EL0_CONTEXT_YIELDED);
  wait_request(p,SYSCALL_WAIT_DEADLINE,0,1);
  arguments(SYSCALL_NOP,0);
  assert(el0_context_resume(peer) && el0_context_syscall_begin(1,&call));
  observed=orgos_system_get_process(0,p.instance);
  assert(!observed.call.status && observed.info.wait_kind==IPC_SYSTEM_WAIT_EVENTS &&
      observed.info.wait_events==SYSCALL_WAIT_DEADLINE && observed.info.wait_deadline==1 &&
      observed.info.wait_blocks);
  assert(el0_context_syscall_complete(1,0,0));
  uptime(1); assert(el0_context_deadlines_step() && frame(p).x[1]==SYSCALL_WAIT_DEADLINE);
  request(p,SYSCALL_SLEEP_UNTIL,SYSCALL_SLEEP_MAX_US);
  blocked(p,SYSCALL_SLEEP_MAX_US); assert(el0_context_idle_delay_us(1000)==1000);
  assert(native_retire(p) && native_retire(peer));
  assert(el0_context_deadlines_step() && el0_context_idle_delay_us(1000)==1000);
  puts("Claim-free sleep, deadlines/wrap, all-slot wakeup, ownership, frames, accounting and reuse PASS");
}
