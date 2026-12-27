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
ipc_result_t ipc_system(unsigned int id,uint64_t op,const unsigned char *q,
    size_t n,unsigned char *r,size_t cap) {
  return ipc_process_observation(id,op,q,n,r,cap);
}
UNUSED_SERVICE(ipc_midi_observation)
#undef UNUSED_SERVICE
ipc_result_t ipc_usb_service(unsigned int id,uint64_t op,
    const unsigned char *q,size_t n,unsigned char *r,size_t cap) {
  return ipc_usb(id,op,q,n,r,cap);
}
uint64_t timer_uptime_us(void) {return counter;}

#include "observation_wire.h"
// Actual copied transport through the common system endpoint; CPU edges only
// are modeled. A separately admitted caller observes peers using exact refs.
static ipc_result_t process_observation(unsigned int caller,uint64_t operation,
    process_ref_t target,unsigned char reply[256]) {
  const user_space_t *space=el0_context_slot_space(caller);
  assert(space);
  size_t length=operation==IPC_SYSTEM_PROCESS_TABLE || operation==IPC_SYSTEM_CATALOGUE ?
      0 : operation==IPC_SYSTEM_PROCESS_SLOT || operation==IPC_SYSTEM_APPLICATION ? 8 : 16;
  memset(space->writable.alias,0,16);
  obs_put32(space->writable.alias,target.slot);
  if (length==16) obs_put64(space->writable.alias+8,target.instance);
  memset(space->stack.alias,0xa7,256);
  claim(caller);
  uint64_t args[]={IPC_ENDPOINT_SYSTEM,operation,length ? space->image->writable.start : 0,
      length,space->image->stack.start,256};
  ipc_outcome_t outcome;
  assert(ipc_transfer(caller,args,ipc_endpoints,ipc_endpoint_count,&outcome));
  memcpy(reply,space->stack.alias,256);
  assert(el0_context_syscall_complete(caller,0,0));
  return outcome.result;
}
static void structured_observation_native(void) {
  process_ref_t a,b,c;
  unsigned int high=PROCESS_CAPACITY-1;
  assert(el0_context_create_application(0,test_application(),&a)==PROCESS_OK);
  assert(el0_context_create_application(high,test_application(),&b)==PROCESS_OK);
  unsigned char reply[256];
  ipc_result_t r=process_observation(high,IPC_SYSTEM_CATALOGUE,a,reply);
  assert(!r.status && r.length==IPC_SYSTEM_CATALOGUE_SIZE && obs_get64(reply+8)==2);
  for (unsigned int n=0;n<2;n++) {
    r=process_observation(high,IPC_SYSTEM_APPLICATION,(process_ref_t){n,0},reply);
    const application_t *app=application_catalogue_at(n);
    assert(!r.status && r.length==IPC_SYSTEM_APPLICATION_SIZE && !obs_get64(reply) &&
        obs_get64(reply+16)==app->selector &&
        !memcmp(reply+48,app->image.identity.bytes,32));
  }
  r=process_observation(high,IPC_SYSTEM_APPLICATION,(process_ref_t){2,0},reply);
  assert(!r.status && obs_get64(reply)==IPC_SYSTEM_END);
  r=process_observation(high,IPC_SYSTEM_PROCESS_TABLE,a,reply);
  assert(!r.status && obs_get64(reply+8)==PROCESS_CAPACITY &&
      obs_get64(reply+16)==2 && obs_get64(reply+24)==PROCESS_CAPACITY-2);
  r=process_observation(high,IPC_SYSTEM_PROCESS_SLOT,a,reply);
  assert(!r.status && obs_get64(reply+8)==a.slot && obs_get64(reply+16)==a.instance);
  r=process_observation(high,IPC_SYSTEM_PROCESS,a,reply);
  assert(!r.status && !obs_get64(reply) && obs_get64(reply+104)==test_application()->selector &&
      obs_get64(reply+112) && !memcmp(reply+160,test_application()->image.identity.bytes,32));
  r=process_observation(high,IPC_SYSTEM_PROCESS_MAPPING,a,reply);
  assert(r.status==SYSCALL_EACCES && reply[0]==0xa7);
  assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,b));
  r=process_observation(high,IPC_SYSTEM_PROCESS_MAPPING,a,reply);
  assert(!r.status && !obs_get64(reply));
  // Replacing an association between discovery and inspection cannot resolve
  // the old reference to a new process, even when pages are reused.
  assert(native_retire(a));
  r=process_observation(high,IPC_SYSTEM_PROCESS,a,reply);
  assert(!r.status && obs_get64(reply)==IPC_SYSTEM_STALE);
  assert(el0_context_create_application(0,application_catalogue_lookup(APPLICATION_CONSOLE),&c)==PROCESS_OK);
  r=process_observation(high,IPC_SYSTEM_PROCESS,a,reply);
  assert(!r.status && obs_get64(reply)==IPC_SYSTEM_STALE);
  r=process_observation(high,IPC_SYSTEM_PROCESS,c,reply);
  assert(!r.status && obs_get64(reply+104)==APPLICATION_CONSOLE);
  assert(el0_context_terminate(c));el0_context_reclaim_step();
  r=process_observation(high,IPC_SYSTEM_PROCESS,c,reply);
  assert(!r.status && obs_get64(reply+40)==IPC_SYSTEM_LIFETIME_TERMINATED &&
      obs_get64(reply+48)==IPC_SYSTEM_RECLAIM_COMPLETE);
  assert(native_retire(c) && native_retire(b));
  puts("Structured process observation: actual copied IPC/catalogue/occupancy/exact reuse/reclamation/authority PASS");
}

extern void development_console_peers_prepare(void);
extern bool development_console_peers_step(void);
static void console_peers_native(void) {
  fixed_multiprocess_script=true;application_status=0;
  development_console_peers_prepare();console_session_boot(true);
  unsigned int terminated=0;
  for (unsigned int n=0;n<4000 && !console_peer_passes;n++) {
    counter+=1000;el0_context_reclaim_step();
    uint64_t before=native_entries;
    if (!development_console_peers_step()) console_session_step();
    assert(native_entries-before<=1);
    if (session.phase==CONSOLE_PHASE_EXECUTE && el0_context_live(session.process) &&
        info(0).lifetime==EL0_INSTANCE_TERMINATED &&
        info(PROCESS_CAPACITY-1).lifetime==EL0_INSTANCE_TERMINATED &&
        terminated<2) {
      assert(session.process.slot==1 && session.assigned==255);
      counter+=2000000;assert(el0_context_terminate(session.process));terminated++;
    }
  }
  assert(console_peer_passes==1 && terminated==2);
  for (unsigned int n=0;n<PROCESS_CAPACITY;n++)
    if (!el0_context_empty(n)) assert(native_retire(test_reference(n)));
  session=(__typeof__(session)){0};fixed_multiprocess_script=false;application_status=-7;
  puts("Console peers: actual fixed target procedure/recovery/isolation, at most one entry per outer pass PASS");
}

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
  console_peers_native();
  structured_observation_native();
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
    assert(application_authority_grant(APPLICATION_GRANT_USB_POLICY,processes[id]) &&
        usb_hardware_authority_grant(processes[id]) &&
        application_authority_grant(APPLICATION_GRANT_OBSERVATION,processes[id]) &&
        system_irq_authority_grant(processes[id]) && system_audit_authority_grant(processes[id]) &&
        system_msi_authority_grant(processes[id]) && application_authority_grant(APPLICATION_GRANT_MIDI_POLICY,processes[id]) &&
        application_authority_grant(APPLICATION_GRANT_MIDI_PROVISION,processes[id]));
    assert(!terminal_syscall_authorized(id));
    native_translations=0;claim(id);
    assert(native_translations==8+4*(PROCESS_CAPACITY-1U));
    assert(application_authority_authorized(APPLICATION_GRANT_USB_POLICY,id) && usb_hardware_authority_authorized(id) &&
        application_authority_authorized(APPLICATION_GRANT_OBSERVATION,id) && system_irq_authority_authorized(id) &&
        system_audit_authority_authorized(id) && system_msi_authority_authorized(id) &&
        application_authority_authorized(APPLICATION_GRANT_MIDI_POLICY,id) && application_authority_authorized(APPLICATION_GRANT_MIDI_PROVISION,id));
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
    application_authority_revoke(APPLICATION_GRANT_USB_POLICY,id,processes[id].instance);
    usb_hardware_authority_revoke(id,processes[id].instance);
    application_authority_revoke(APPLICATION_GRANT_OBSERVATION,id,processes[id].instance);
    system_authority_revoke(id,processes[id].instance);
    application_authority_revoke(APPLICATION_GRANT_MIDI_POLICY,id,processes[id].instance);
    application_authority_revoke(APPLICATION_GRANT_MIDI_PROVISION,id,processes[id].instance);
    claim(id);policy(id,false,SYSCALL_EACCES);
    assert(el0_context_syscall_complete(id,0,0));
  }
  unsigned int high=PROCESS_CAPACITY-1U;
  unsigned char observation[256];
  // Retained high-slot resources block destruction until their original
  // owner reconciles; unrelated peers keep their spaces and instances.
  assert(terminal_request_grant(processes[high]));terminal_step();
  assert(terminal_get_info().context_id==high && terminal_get_info().state==TERMINAL_APPLICATION);
  rx_empty=false;
  assert(el0_context_terminate(processes[high]));el0_context_reclaim_step();
  assert(info(high).reclamation==INSTANCE_RECLAIM_PENDING &&
      el0_context_destroy(processes[high])==PROCESS_REJECTED);
  native_accounting_expect(10*(PROCESS_CAPACITY-1),10,0,0);
  assert(!process_observation(0,IPC_SYSTEM_PROCESS,processes[high],observation).status &&
      obs_get64(observation+48)==IPC_SYSTEM_RECLAIM_PENDING);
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
  assert(!process_observation(0,IPC_SYSTEM_PROCESS,processes[high],observation).status &&
      obs_get64(observation+48)==IPC_SYSTEM_RECLAIM_BLOCKED);
  native_accounting_expect(10*(PROCESS_CAPACITY-1),10,0,0);
  assert(info(high).reclamation==INSTANCE_RECLAIM_BLOCKED &&
      el0_context_destroy(processes[high])==PROCESS_REJECTED);
  midi_close_failed=false;el0_context_reclaim_step();
  assert(el0_context_destroy(processes[high])==PROCESS_OK);
  for (unsigned int n=0;n<high;n++) assert(native_retire(processes[n]));
  // Ordinary console recovery leaves an unrelated high-slot process and
  // its resource untouched. Boot preference zero conveys no inherent grant.
  process_ref_t peer,zero;
  assert(el0_context_create_application(0,test_application(),&zero)==PROCESS_OK);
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
  process_ref_t console=test_reference(1);
  assert(console.instance && el0_context_live(console));
  assert(el0_context_terminate(console));
  for (unsigned int n=0;n<80;n++) {counter+=10000;supervisor_tick();}
  process_ref_t fresh=test_reference(1);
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
  assert(el0_context_live(zero) && !info(0).resumptions);
  assert(!application_authority_grant(APPLICATION_GRANT_OBSERVATION,console)); // Destroyed exact owner.
  claim(0);
  assert(!application_authority_authorized(APPLICATION_GRANT_OBSERVATION,0) &&
      !application_authority_authorized(APPLICATION_GRANT_USB_POLICY,0) && !system_irq_authority_authorized(0) &&
      !terminal_syscall_authorized(0));
  assert(el0_context_syscall_complete(0,0,0));
  claim(fresh.slot);
  assert(application_authority_authorized(APPLICATION_GRANT_OBSERVATION,fresh.slot) &&
      application_authority_authorized(APPLICATION_GRANT_USB_POLICY,fresh.slot) && usb_hardware_authority_authorized(fresh.slot) &&
      system_irq_authority_authorized(fresh.slot) && system_audit_authority_authorized(fresh.slot) &&
      system_msi_authority_authorized(fresh.slot) && application_authority_authorized(APPLICATION_GRANT_MIDI_POLICY,fresh.slot) &&
      application_authority_authorized(APPLICATION_GRANT_MIDI_PROVISION,fresh.slot) && terminal_syscall_authorized(fresh.slot));
  assert(el0_context_syscall_complete(fresh.slot,0,0));
  assert(native_retire(fresh) && native_retire(peer) && native_retire(zero));
  // No slot is reusable: admission fails once without evicting any owner.
  session=(__typeof__(session)){0};
  for (unsigned int n=0;n<PROCESS_CAPACITY;n++)
    assert(el0_context_create_application(n,test_application(),&processes[n])==PROCESS_OK);
  console_session_boot(true);supervisor_tick();
  assert(session.phase==CONSOLE_PHASE_DEGRADED && session.attempts==1 && !session.process.instance);
  for (unsigned int n=0;n<PROCESS_CAPACITY;n++) {
    assert(el0_context_live(processes[n]) && !info(n).resumptions);
    assert(native_retire(processes[n]));
  }
  // An allocator refusal does not consume a process identity or retain grants.
  session=(__typeof__(session)){0};factory_injection_clear();fail_acquire=1;
  uint64_t before_sequence=native_process_sequence();
  console_session_boot(true);supervisor_tick();
  assert(session.phase==CONSOLE_PHASE_DEGRADED && session.attempts==1 && !session.process.instance &&
      session.assigned==0 && native_process_sequence()==before_sequence);
  for (unsigned int n=0;n<PROCESS_CAPACITY;n++) assert(el0_context_empty(n));
  factory_injection_clear();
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
  assert(!application_authority_grant(APPLICATION_GRANT_USB_POLICY,diagnostic));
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
