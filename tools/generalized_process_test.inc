#include "observation_wire.h"
#include "process_reference_test.h"
#include "process_space.h"
#include "user_memory.h"
extern user_space_ref_t native_process_space(unsigned int);
static bool fail_attachment, fail_entry;
extern bool __real_user_space_attach(user_space_ref_t,process_ref_t,
    const user_space_t **);
bool __wrap_user_space_attach(user_space_ref_t owner,process_ref_t process,
    const user_space_t **out) {
  if (fail_attachment) return false;
  bool ok=__real_user_space_attach(owner,process,out);
  if (ok) {
    user_space_borrow_t borrow;
    const user_space_t *duplicate=NULL;
    assert(!user_space_borrow(owner,&borrow));
    assert(user_space_destroy(owner)==USER_SPACE_REJECTED);
    assert(!__real_user_space_attach(owner,process,&duplicate) && !duplicate);
    assert(!mmu_activate_process_space(process)); // Not yet published READY.
  }
  return ok;
}
extern bool __real_kernel_user_instruction_valid(const user_space_t *,vaddr_t,
    paddr_t *);
bool __wrap_kernel_user_instruction_valid(const user_space_t *space,vaddr_t pc,
    paddr_t *pa) {
  return !fail_entry && __real_kernel_user_instruction_valid(space,pc,pa);
}
static void failed_process(process_result_t expected) {
  page_stats_t before=factory_stats();
  kernel_roots_t roots=*kernel_roots_current();
  process_ref_t output={7,99};
  uint64_t sequence=native_process_sequence();
  bool old_usb=policy_enabled,old_midi=midi_enabled,old_msi=msi_enabled;
  const user_space_t *peer_space=el0_context_slot_space(1);
  el0_context_info_t peer_before=info(1);
  exception_frame_t peer_frame;
  bool peer_has_frame=el0_context_get_frame(1,&peer_frame);
  static unsigned char peer_saved_data[EL0_APP_DATA_BYTES];
  static unsigned char peer_saved_stack[EL0_STACK_BYTES];
  if (peer_space) {
    memcpy(peer_saved_data,peer_space->writable.alias,sizeof(peer_saved_data));
    memcpy(peer_saved_stack,peer_space->stack.alias,sizeof(peer_saved_stack));
  }
  assert(el0_context_create_application(0,test_application(),&output)==expected);
  assert(output.slot==7 && output.instance==99 && el0_context_empty(0));
  assert(native_process_sequence()==sequence && policy_enabled==old_usb &&
      midi_enabled==old_midi && msi_enabled==old_msi);
  page_stats_t after=factory_stats();assert(!memcmp(&before,&after,sizeof(before)));
  assert(!memcmp(&roots,kernel_roots_current(),sizeof(roots)));
  el0_context_info_t peer_after=info(1);
  exception_frame_t peer_after_frame;
  assert(el0_context_get_frame(1,&peer_after_frame)==peer_has_frame &&
      !memcmp(&peer_frame,&peer_after_frame,sizeof(peer_frame)) &&
      !memcmp(&peer_before,&peer_after,sizeof(peer_before)));
  if (peer_space) assert(!memcmp(peer_saved_data,peer_space->writable.alias,
      sizeof(peer_saved_data)) && !memcmp(peer_saved_stack,peer_space->stack.alias,
      sizeof(peer_saved_stack)));
  assert(mmu_kernel_valid());
}
static void generalized_process_tests(void) {
  page_stats_t baseline=factory_stats();
  masked=true;failed_process(PROCESS_UNAVAILABLE);masked=false;
  user_space_ref_t untouched={7,99};
  assert(user_space_create(test_application(),(user_space_contents_t)9,&untouched)==USER_SPACE_REJECTED &&
      untouched.slot==7 && untouched.generation==99);
  exception_frame_t diagnostic={.elr=0x90000,.sp=EL0_STACK_TOP,.sp_el0=EL0_STACK_TOP};
  process_ref_t zeroed;
  assert(el0_context_create_diagnostic(0,test_application(),&diagnostic,&zeroed)==PROCESS_OK);
  const user_space_t *zero_space=el0_context_space(zeroed);
  for (unsigned int n=0;n<EL0_APP_DATA_BYTES;n++)assert(!zero_space->writable.alias[n]);
  for (unsigned int n=0;n<EL0_STACK_BYTES;n++)assert(!zero_space->stack.alias[n]);
  assert(native_retire(zeroed));
  puts("Process initialization: factory-selected diagnostic zeros and application template contracts PASS");
  for (unsigned int n=1;n<=7;n++) {
    factory_injection_clear();fail_acquire=n;failed_process(PROCESS_UNAVAILABLE);
  }
  factory_injection_clear();fail_registration=true;failed_process(PROCESS_FAILED);
  factory_injection_clear();fail_attachment=true;failed_process(PROCESS_FAILED);
  fail_attachment=false;fail_entry=true;failed_process(PROCESS_FAILED);fail_entry=false;
  factory_injection_clear();
  process_ref_t retained_peer;
  assert(el0_context_create_application(1,test_application(),&retained_peer)==PROCESS_OK);
  assert(application_authority_grant(APPLICATION_GRANT_USB_POLICY,retained_peer) &&
      usb_hardware_authority_grant(retained_peer) &&
      application_authority_grant(APPLICATION_GRANT_OBSERVATION,retained_peer) &&
      system_irq_authority_grant(retained_peer) && system_audit_authority_grant(retained_peer) &&
      system_msi_authority_grant(retained_peer) && application_authority_grant(APPLICATION_GRANT_MIDI_POLICY,retained_peer) &&
      application_authority_grant(APPLICATION_GRANT_MIDI_PROVISION,retained_peer));
  factory_injection_clear();fail_acquire=4;failed_process(PROCESS_UNAVAILABLE);
  factory_injection_clear();fail_attachment=true;failed_process(PROCESS_FAILED);
  fail_attachment=false;fail_entry=true;failed_process(PROCESS_FAILED);fail_entry=false;
  factory_injection_clear();trap=CALL;
  assert(el0_context_resume(retained_peer));
  el0_syscall_request_t grant_call;
  assert(el0_context_syscall_begin(1,&grant_call));
  assert(application_authority_authorized(APPLICATION_GRANT_USB_POLICY,1) && usb_hardware_authority_authorized(1) &&
      application_authority_authorized(APPLICATION_GRANT_OBSERVATION,1) && system_irq_authority_authorized(1) &&
      system_audit_authority_authorized(1) && system_msi_authority_authorized(1) &&
      application_authority_authorized(APPLICATION_GRANT_MIDI_POLICY,1) && application_authority_authorized(APPLICATION_GRANT_MIDI_PROVISION,1));
  assert(el0_context_syscall_complete(1,0,0));
  assert(native_retire(retained_peer));
  user_space_ref_t a,b;
  assert(user_space_create(test_application(),USER_SPACE_APPLICATION,&a)==USER_SPACE_OK && user_space_create(test_application(),USER_SPACE_APPLICATION,&b)==USER_SPACE_OK);
  failed_process(PROCESS_UNAVAILABLE);
  assert(user_space_destroy(a)==USER_SPACE_OK && user_space_destroy(b)==USER_SPACE_OK);
  process_ref_t first,peer;
  assert(el0_context_create_application(0,test_application(),&first)==PROCESS_OK);
  assert(el0_context_create_application(1,test_application(),&peer)==PROCESS_OK);
  const user_space_t *x=el0_context_space(first),*y=el0_context_space(peer);
  assert(x && y && x->image==y->image && x->tables!=y->tables &&
      x->writable.alias!=y->writable.alias && x->stack.alias!=y->stack.alias);
  user_space_ref_t original_space=native_process_space(0);
  user_space_borrow_t borrow;
  assert(!user_space_borrow(original_space,&borrow));
  assert(user_space_destroy(original_space)==USER_SPACE_REJECTED);
  assert(!user_space_return((user_space_borrow_t){original_space,1,x}));
  process_ref_t unchanged_output={9,88};
  assert(el0_context_create_application(0,test_application(),&unchanged_output)==PROCESS_REJECTED);
  assert(unchanged_output.slot==9 && unchanged_output.instance==88);
  assert(el0_context_destroy(first)==PROCESS_REJECTED && el0_context_live(first));
  assert(!mmu_activate_borrowed_space((user_space_borrow_t){.space=x}));
  assert(mmu_activate_process_space(first));
  assert(el0_context_create_application(0,test_application(),NULL)==PROCESS_REJECTED);
  assert(mmu_restore_kernel_space());
  trap=CALL;assert(el0_context_resume(first));
  el0_syscall_request_t request;assert(el0_context_syscall_begin(0,&request));
  assert(el0_context_destroy(first)==PROCESS_REJECTED && !el0_context_terminate(first));
  assert(el0_context_destroy(peer)==PROCESS_REJECTED && !mmu_activate_process_space(peer));
  assert(el0_context_syscall_complete(0,0,0));
  assert(terminal_request_grant(first));rx_empty=true;terminal_step();
  assert(terminal_get_info().state==TERMINAL_APPLICATION);
  rx_empty=false;
  assert(el0_context_terminate(first));
  assert(el0_context_destroy(first)==PROCESS_REJECTED &&
      el0_context_associated(first) && el0_context_space(first)==x);
  assert(!mmu_activate_process_space(first));
  rx_empty=true;el0_context_reclaim_step();
  paddr_t root=x->space->root_physical,data_pa=x->writable.physical.start;
  paddr_t stack_pa=x->stack.physical.start;
  assert(el0_context_destroy(first)==PROCESS_OK && el0_context_empty(0));
  for (unsigned int n=0;n<16;n++) {
    process_ref_t current;
    assert(el0_context_create_application(0,test_application(),&current)==PROCESS_OK);
    const user_space_t *space=el0_context_space(current);
    assert(current.instance>first.instance && space->space->root_physical==root &&
        space->writable.physical.start==data_pa && space->stack.physical.start==stack_pa);
    assert(!el0_context_associated(first) && !el0_context_resume(first) &&
        el0_context_destroy(first)==PROCESS_REJECTED && !el0_context_terminate(first));
    assert(user_space_destroy(original_space)==USER_SPACE_REJECTED &&
        !user_space_borrow(original_space,&borrow));
    factory_initial_bytes(space);
    assert(el0_context_associated(peer) && el0_context_space(peer)==y);
    memset(space->writable.alias,0xa5,EL0_APP_DATA_BYTES);
    memset(space->stack.alias,0x5a,EL0_STACK_BYTES);
    if (n==0) {
      observe_irqs=true;kernel_irq_arm();trap=FAULT;
      assert(el0_context_resume(current));
      el0_context_fault_t fault;
      assert(el0_context_get_fault(current,&fault) && fault.evidence.finalized &&
          fault.evidence.continuation_valid && fault.evidence.process.instance==current.instance);
      observe_irqs=false;
    } else assert(el0_context_terminate(current));
    assert(el0_context_destroy(current)==PROCESS_OK);
  }
  assert(native_retire(peer));
  page_stats_t after=factory_stats();assert(!memcmp(&baseline,&after,sizeof(baseline)));
  // Actual console creation failure, injected in the production allocator
  // and entry audit rather than replacing the supervisor's admission API.
  supervisor_fresh();factory_injection_clear();fail_acquire=1;
  console_session_boot(true);supervisor_tick();
  assert(session.phase==CONSOLE_PHASE_DEGRADED && el0_context_empty(0) &&
      session.launch==CONSOLE_SESSION_SPACE_UNAVAILABLE && !session.process.instance);
  after=factory_stats();assert(!memcmp(&baseline,&after,sizeof(after)));
  supervisor_fresh();factory_injection_clear();fail_entry=true;
  console_session_boot(true);supervisor_tick();fail_entry=false;
  assert(session.phase==CONSOLE_PHASE_DEGRADED && el0_context_empty(0) &&
      session.launch==CONSOLE_SESSION_ADMISSION_FAILED && !session.process.instance);
  after=factory_stats();assert(!memcmp(&baseline,&after,sizeof(after)));
  factory_injection_clear();
  puts("Generalized processes: real factory creation/attachment/rollback/exhaustion/claims/terminal/destruction/PA reuse PASS");
}

#ifdef PROCESS_RELEASE_FAILURE_TEST
static void generalized_process_release_failure(void) {
  factory_injection_clear();
  page_stats_t baseline=factory_stats();
  process_ref_t process;
  assert(el0_context_create_application(0,test_application(),&process)==PROCESS_OK);
  user_space_ref_t owner=native_process_space(0);
  observe_irqs=true;kernel_irq_arm();trap=FAULT;
  assert(el0_context_resume(process));observe_irqs=false;
  el0_context_fault_t before,after;
  assert(el0_context_get_fault(process,&before) && before.evidence.finalized);
  uint64_t sequence=native_process_sequence();
  fail_release=3;
  assert(el0_context_destroy(process)==PROCESS_CORRUPT);
  el0_context_info_t retained=info(0);
  assert(retained.instance==process.instance && retained.space_corrupt &&
      el0_context_info_allocated(&retained) && retained.lifetime==EL0_INSTANCE_TERMINATED);
  assert(el0_context_get_fault(process,&after) && !memcmp(&before,&after,sizeof(before)));
  assert(el0_context_destroy(process)==PROCESS_CORRUPT &&
      el0_context_create_application(0,test_application(),NULL)==PROCESS_REJECTED &&
      user_space_destroy(owner)==USER_SPACE_CORRUPT && !mmu_activate_process_space(process));
  assert(native_process_sequence()==sequence && !el0_context_empty(0));
  native_accounting_expect(0,0,8,0);
  page_stats_t held=factory_stats();
  assert(held.allocated_pages==baseline.allocated_pages+8 && mmu_kernel_valid());
  factory_injection_clear();
  process_ref_t peer;
  assert(el0_context_create_application(1,test_application(),&peer)==PROCESS_OK);
  extern uint32_t native_process_observation(uint64_t,process_ref_t,uint64_t *);
  uint64_t observed[29]={0};
  assert(native_process_observation(IPC_SYSTEM_PROCESS,process,observed)==IPC_SYSTEM_AVAILABLE &&
      observed[15] && !observed[13] && !observed[12]);
  assert(native_process_observation(IPC_SYSTEM_PROCESS_MAPPING,process,observed)==IPC_SYSTEM_UNAVAILABLE);
  assert(native_process_observation(IPC_SYSTEM_PROCESS_FAULT,process,observed)==IPC_SYSTEM_AVAILABLE &&
      observed[1]==process.instance);
  assert(native_retire(peer));
  page_stats_t final=factory_stats();assert(!memcmp(&held,&final,sizeof(held)));
  puts("Process release invariant: exact terminated record/evidence retained, 8 pages quarantined, peer allocation/release safe PASS");
}
#endif

void mixed_image_tests(void) {
  factory_injection_clear();
  page_stats_t before=factory_stats();
  const application_t *console=application_catalogue_lookup(APPLICATION_CONSOLE);
  const application_t *diagnostic=application_catalogue_lookup(APPLICATION_DIAGNOSTIC);
  process_ref_t unchanged={7,99};
  application_t foreign=*console;
  uint64_t sequence=native_process_sequence();
  assert(el0_context_create_application(0,NULL,&unchanged)==PROCESS_REJECTED &&
      el0_context_create_application(0,&foreign,&unchanged)==PROCESS_REJECTED &&
      unchanged.slot==7 && unchanged.instance==99 &&
      native_process_sequence()==sequence);
  process_ref_t selected[2];
  assert(el0_context_create_application(0,diagnostic,&selected[0])==PROCESS_OK &&
      el0_context_create_application(1,console,&selected[1])==PROCESS_OK);
  const user_space_t *spaces[2]={el0_context_space(selected[0]),
      el0_context_space(selected[1])};
  for (unsigned int id=0;id<2;id++) {
    const user_space_t *space=spaces[id],*peer=spaces[1U-id];
    const application_image_t *image=space->image;
    unsigned char byte=0,changed[19],peer_before[19];
    memset(changed,0xa0+id,sizeof(changed));
    memcpy(peer_before,peer->writable.alias+4090,sizeof(peer_before));
    assert(user_memory_copy_from(id,&byte,image->constants.start,1) &&
        byte==image->constants.backing[0] &&
        byte!=peer->image->constants.backing[0]);
    assert(user_memory_copy_to(id,image->writable.start+4090,changed,sizeof(changed)) &&
        !memcmp(space->writable.alias+4090,changed,sizeof(changed)) &&
        !memcmp(peer->writable.alias+4090,peer_before,sizeof(peer_before)));
    byte=0xaa;
    const vaddr_t denied[]={image->text.start,image->constants.end,
        (uintptr_t)image->data_template,(uintptr_t)peer->image->constants.backing,
        (uintptr_t)peer->writable.alias,peer->writable.physical.start};
    for (unsigned int n=0;n<sizeof(denied)/sizeof(denied[0]);n++) {
      assert(!user_memory_copy_from(id,&byte,denied[n],1) && byte==0xaa);
      assert(!user_memory_copy_to(id,denied[n],&byte,1));
    }
    user_space_t substituted=*space;substituted.image=peer->image;
    assert(!user_space_owned(&substituted) && !kernel_user_valid(&substituted));
    assert(!application_authority_grant(APPLICATION_GRANT_USB_POLICY,(process_ref_t){id,selected[1U-id].instance}));
  }
  assert(native_retire(selected[0]) && native_retire(selected[1]));
  process_ref_t first,replacement;
  assert(el0_context_create_application(0,diagnostic,&first)==PROCESS_OK);
  observe_irqs=true;kernel_irq_arm();trap=FAULT;
  assert(el0_context_resume(first));observe_irqs=false;
  el0_context_fault_t historical;
  assert(el0_context_get_fault(first,&historical));
  static kernel_irq_record_t irq[2],later[2];
  assert(kernel_irq_read(irq));
  paddr_t root=info(0).address_space_root;
  assert(el0_context_destroy(first)==PROCESS_OK);
  assert(el0_context_create_application(0,console,&replacement)==PROCESS_OK);
  const user_space_t *space=el0_context_space(replacement);
  assert(space->image==&console->image && info(0).address_space_root==root &&
      memcmp(space->image->identity.bytes,historical.evidence.image.bytes,32) &&
      !memcmp(historical.evidence.image.bytes,diagnostic->image.identity.bytes,32));
  assert(!memcmp(space->writable.alias,console->image.data_template,console->image.data_size));
  forbid_inspection=native_forbid_live_audit=true;
  assert(kernel_irq_read(later) && !memcmp(irq,later,sizeof(irq)));
  forbid_inspection=native_forbid_live_audit=false;
  assert(native_retire(replacement));
  page_stats_t after=factory_stats();assert(!memcmp(&before,&after,sizeof(before)));
  puts("Mixed images: selected templates/mappings and controlled copies, PA reuse and historical image identity PASS");
}

#ifdef PROCESS_CREATION_QUARANTINE_TEST
static void generalized_creation_quarantine(void) {
  factory_injection_clear();assert(execution_watchdog_init());
  unsigned int slot=PROCESS_CAPACITY-1;
  uint64_t sequence=native_process_sequence();
  process_ref_t untouched={99,55};
  fail_entry=true;fail_release=1;
  assert(el0_context_create_application(slot,test_application(),&untouched)==PROCESS_CORRUPT);
  fail_entry=false;
  assert(untouched.slot==99 && untouched.instance==55 && native_process_sequence()==sequence);
  assert(info(slot).state==EL0_CONTEXT_QUARANTINED && !info(slot).instance && !el0_context_empty(slot));
  extern uint32_t native_process_observation(uint64_t,process_ref_t,uint64_t *);
  uint64_t values[29]={0};
  assert(native_process_observation(IPC_SYSTEM_PROCESS_SLOT,(process_ref_t){slot,0},values)==IPC_SYSTEM_AVAILABLE &&
      values[0]==slot && !values[1] && values[2]==IPC_SYSTEM_PROCESS_QUARANTINED && values[3] && values[4]);
  memset(values,0,sizeof(values));
  assert(native_process_observation(IPC_SYSTEM_PROCESS_TABLE,(process_ref_t){slot,0},values)==IPC_SYSTEM_AVAILABLE &&
      values[0]==PROCESS_CAPACITY && values[1]==1 && values[2]==PROCESS_CAPACITY-1);
  native_accounting_expect(0,0,10,0);
  puts("Structured observation: actual unpublished high-slot quarantine has no fabricated process reference PASS");
}
#endif
