#include "user_memory.h"
#include "time_abi.h"
#include "kernel_roots.h"
extern bool development_multiprocess_step(void);

// Unselected service bodies are modeled; endpoint lookup/admission, staging,
// copies, echo, time, console, syscall and domain owners are production code.
#define UNUSED_SERVICE(name) \
ipc_result_t name(unsigned int id,uint64_t op,const unsigned char *q, \
    size_t n,unsigned char *r,size_t cap) { \
  (void)id;(void)op;(void)q;(void)n;(void)r;(void)cap; \
  return (ipc_result_t){SYSCALL_EACCES,0}; \
}
UNUSED_SERVICE(ipc_memory)
UNUSED_SERVICE(ipc_system)
UNUSED_SERVICE(ipc_midi_observation)
#undef UNUSED_SERVICE
ipc_result_t ipc_usb_service(unsigned int id,uint64_t op,
    const unsigned char *q,size_t n,unsigned char *r,size_t cap) {
  return ipc_usb(id,op,q,n,r,cap);
}
uint64_t timer_uptime_us(void) {return counter;}

static void multiprocess_capacity_tests(void) {
  assert(PROCESS_CAPACITY>=4);
  factory_injection_clear();
  assert(execution_watchdog_init());
  page_stats_t baseline=factory_stats();
  // Actual finite coordinator: CPU transitions are the sole execution model.
  fixed_multiprocess_script=true;application_status=0;rx_empty=true;
  bool finished=false;
  for (unsigned int step=0;!finished && step<2000;step++) {
    counter+=1000;el0_context_reclaim_step();
    uint64_t before=native_entries;
    finished=development_multiprocess_step();
    assert(native_entries-before<=1);
  }
  assert(finished && multiprocess_passes==1);
  for (unsigned int n=0;n<PROCESS_CAPACITY;n++) assert(el0_context_empty(n));
  fixed_multiprocess_script=false;application_status=-7;
  page_stats_t after=factory_stats();assert(!memcmp(&baseline,&after,sizeof(after)));
  assert(kernel_roots_current()->count==KERNEL_PERMANENT_ROOTS);
  factory_injection_clear();fail_acquire=4;
  process_ref_t unchanged={PROCESS_CAPACITY,99};
  uint64_t sequence=native_process_sequence();
  assert(el0_context_create_application(PROCESS_CAPACITY-1U,test_application(),&unchanged)==PROCESS_UNAVAILABLE &&
      unchanged.slot==PROCESS_CAPACITY && unchanged.instance==99 &&
      el0_context_empty(PROCESS_CAPACITY-1U) && native_process_sequence()==sequence);
  after=factory_stats();assert(!memcmp(&baseline,&after,sizeof(after)));
  factory_injection_clear();
  // Configured capacity adds no nonexistent hierarchy or selected-stack AT.
  extern uint64_t native_translations;
  process_ref_t sole;
  assert(el0_context_create_application(PROCESS_CAPACITY-1U,test_application(),&sole)==PROCESS_OK);
  candidate_validations=0;assert(mmu_kernel_valid());
  assert(candidate_validations==1);
  static kernel_irq_record_t historical[2],readback[2];
  observe_irqs=true;kernel_irq_arm();
  native_translations=0;claim(sole.slot);
  observe_irqs=false;
  assert(kernel_irq_read(historical) && historical[1].execution.process.slot==sole.slot &&
      historical[1].execution.process.instance==sole.instance);
  assert(native_translations==8);
  assert(el0_context_syscall_complete(sole.slot,0,0) && native_retire(sole));
  forbid_inspection=native_forbid_live_audit=true;
  assert(kernel_irq_read(readback) && !memcmp(historical,readback,sizeof(historical)));
  forbid_inspection=native_forbid_live_audit=false;
  // All ordinary slots have the same endpoint/grant rules; no bit mask.
  process_ref_t processes[PROCESS_CAPACITY];
  for (unsigned int n=0;n<PROCESS_CAPACITY;n++)
    assert(el0_context_create_application(n,test_application(),&processes[n])==PROCESS_OK);
  candidate_validations=0;assert(mmu_kernel_valid());
  assert(candidate_validations==PROCESS_CAPACITY);
  for (unsigned int id=0;id<PROCESS_CAPACITY;id++) {
    const user_space_t *space=el0_context_space(processes[id]);
    unsigned char value=0x90+id;
    assert(user_memory_copy_to(id,space->image->writable.start,&value,1));
    assert(usb_policy_authority_grant(processes[id]) &&
        usb_hardware_authority_grant(processes[id]) &&
        memory_observation_authority_grant(processes[id]) &&
        system_irq_authority_grant(processes[id]) && system_audit_authority_grant(processes[id]) &&
        system_msi_authority_grant(processes[id]) && midi_policy_authority_grant(processes[id]) &&
        midi_provision_authority_grant(processes[id]));
    assert(!terminal_syscall_authorized(id));
    native_translations=0;claim(id);
    assert(native_translations==8+4*(PROCESS_CAPACITY-1U));
    assert(usb_policy_authority_authorized(id) && usb_hardware_authority_authorized(id) &&
        memory_observation_authority_authorized(id) && system_irq_authority_authorized(id) &&
        system_audit_authority_authorized(id) && system_msi_authority_authorized(id) &&
        midi_policy_authority_authorized(id) && midi_provision_authority_authorized(id));
    uint64_t args[]={IPC_ENDPOINT_ECHO,IPC_ECHO,space->image->writable.start,1,
        space->image->stack.start,1};
    ipc_outcome_t outcome;
    assert(ipc_transfer(id,args,ipc_endpoints,ipc_endpoint_count,&outcome) &&
        outcome.result.status==SYSCALL_OK && outcome.result.length==1 &&
        space->stack.alias[0]==value && outcome.invocations==1);
    const ipc_endpoint_t denied={IPC_ENDPOINT_ECHO,false,ipc_echo};
    assert(ipc_transfer(id,args,&denied,1,&outcome) &&
        outcome.result.status==SYSCALL_EACCES && !outcome.invocations);
    assert(!ipc_transfer((id+1U)%PROCESS_CAPACITY,args,ipc_endpoints,
        ipc_endpoint_count,&outcome));
    assert(el0_context_syscall_complete(id,0,0));
    usb_policy_authority_revoke(id,processes[id].instance);
    usb_hardware_authority_revoke(id,processes[id].instance);
    memory_observation_authority_revoke(id,processes[id].instance);
    system_authority_revoke(id,processes[id].instance);
    midi_policy_authority_revoke(id,processes[id].instance);
    midi_provision_authority_revoke(id,processes[id].instance);
    claim(id);policy(id,false,SYSCALL_EACCES);
    assert(el0_context_syscall_complete(id,0,0));
  }
  unsigned int high=PROCESS_CAPACITY-1U;
  // Retained high-slot resources block destruction until their original
  // owner reconciles; unrelated peers keep their spaces and instances.
  assert(terminal_request_grant(processes[high]));terminal_step();
  assert(terminal_get_info().context_id==high && terminal_get_info().state==TERMINAL_APPLICATION);
  rx_empty=false;
  assert(el0_context_terminate(processes[high]));el0_context_reclaim_step();
  assert(info(high).reclamation==INSTANCE_RECLAIM_PENDING &&
      el0_context_destroy(processes[high])==PROCESS_REJECTED);
  assert(el0_context_live(processes[0]));rx_empty=true;el0_context_reclaim_step();
  assert(el0_context_destroy(processes[high])==PROCESS_OK);
  process_ref_t stale=processes[high];
  assert(el0_context_create_application(high,test_application(),&processes[high])==PROCESS_OK &&
      processes[high].instance!=stale.instance && !el0_context_terminate(stale));
  midi_resource_result_t resource={0};
  claim(high);assert(midi_resources_open(high,1,42,55,&resource)==IPC_MIDI_OK);
  assert(el0_context_syscall_complete(high,0,0));
  midi_close_blocked=true;
  assert(el0_context_terminate(processes[high]));el0_context_reclaim_step();
  assert(info(high).reclamation==INSTANCE_RECLAIM_PENDING &&
      el0_context_destroy(processes[high])==PROCESS_REJECTED);
  midi_close_failed=true;midi_close_blocked=false;el0_context_reclaim_step();
  assert(info(high).reclamation==INSTANCE_RECLAIM_BLOCKED &&
      el0_context_destroy(processes[high])==PROCESS_REJECTED);
  midi_close_failed=false;el0_context_reclaim_step();
  assert(el0_context_destroy(processes[high])==PROCESS_OK);
  for (unsigned int n=0;n<high;n++) assert(native_retire(processes[n]));
  // Ordinary console recovery leaves an unrelated high-slot process and
  // its resource untouched. Boot preference zero conveys no inherent grant.
  process_ref_t peer;
  assert(el0_context_create_application(high,test_application(),&peer)==PROCESS_OK);
  claim(high);assert(midi_resources_open(high,1,42,55,&resource)==IPC_MIDI_OK);
  assert(el0_context_syscall_complete(high,0,0));
  const user_space_t *peer_space=el0_context_space(peer);
  static unsigned char peer_data[EL0_APP_DATA_BYTES],peer_stack[EL0_STACK_BYTES];
  memcpy(peer_data,peer_space->writable.alias,sizeof(peer_data));
  memcpy(peer_stack,peer_space->stack.alias,sizeof(peer_stack));
  exception_frame_t peer_frame;assert(el0_context_get_frame(high,&peer_frame));
  el0_context_info_t peer_before=info(high);
  console_session_boot(true);
  for (unsigned int n=0;n<80;n++) {counter+=10000;supervisor_tick();}
  process_ref_t console=test_reference(0);
  assert(console.instance && el0_context_live(console));
  assert(el0_context_terminate(console));
  for (unsigned int n=0;n<80;n++) {counter+=10000;supervisor_tick();}
  process_ref_t fresh=test_reference(0);
  assert(fresh.instance && fresh.instance!=console.instance && el0_context_live(fresh));
  exception_frame_t peer_after;assert(el0_context_get_frame(high,&peer_after));
  el0_context_info_t peer_now=info(high);
  assert(!memcmp(&peer_frame,&peer_after,sizeof(peer_frame)) &&
      !memcmp(&peer_before,&peer_now,sizeof(peer_before)) &&
      !memcmp(peer_data,peer_space->writable.alias,sizeof(peer_data)) &&
      !memcmp(peer_stack,peer_space->stack.alias,sizeof(peer_stack)));
  midi_cleanup_info_t retained;
  assert(midi_resources_cleanup_info(high,peer.instance,&retained) &&
      retained.resources==1 && retained.instance==peer.instance);
  assert(native_retire(fresh) && native_retire(peer));
  // Retained terminated occupancy still contributes its exact hierarchies.
  for (unsigned int n=0;n<PROCESS_CAPACITY;n++) {
    assert(el0_context_create_application(n,test_application(),&processes[n])==PROCESS_OK);
    assert(el0_context_terminate(processes[n]));
  }
  candidate_validations=0;assert(mmu_kernel_valid());
  assert(candidate_validations==PROCESS_CAPACITY);
  for (unsigned int n=0;n<PROCESS_CAPACITY;n++) assert(native_retire(processes[n]));
  exception_frame_t initial={.elr=0x90000,.sp=EL0_STACK_TOP,.sp_el0=EL0_STACK_TOP};
  process_ref_t diagnostic;
  assert(el0_context_create_diagnostic(high,test_application(),&initial,&diagnostic)==PROCESS_OK);
  assert(!usb_policy_authority_grant(diagnostic));
  claim(high);
  uint64_t echo[]={IPC_ENDPOINT_ECHO,IPC_ECHO,0,0,0,0};
  ipc_outcome_t outcome;
  assert(ipc_transfer(high,echo,ipc_endpoints,ipc_endpoint_count,&outcome) &&
      outcome.result.status==SYSCALL_OK && outcome.invocations==1);
  uint64_t time[]={IPC_ENDPOINT_TIME,IPC_TIME_GET_UPTIME,0,0,EL0_STACK_VA,8};
  assert(ipc_transfer(high,time,ipc_endpoints,ipc_endpoint_count,&outcome) &&
      outcome.result.status==SYSCALL_EACCES && outcome.invocations==1);
  assert(el0_context_syscall_complete(high,0,0) && native_retire(diagnostic));
  after=factory_stats();assert(!memcmp(&baseline,&after,sizeof(after)));
  printf("Capacity %u audit/probe: one occupied hierarchy, 8 selected AT; full %u hierarchies, %u AT; retained %u hierarchies\n",
      PROCESS_CAPACITY,PROCESS_CAPACITY,8+4*(PROCESS_CAPACITY-1U),PROCESS_CAPACITY);
  printf("Configured capacity %u: actual full occupancy, endpoint/grant symmetry, high-slot IPC, fault/watchdog/reuse, pending/blocked release and accounting PASS\n",PROCESS_CAPACITY);
}
