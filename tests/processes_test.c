#include "process_refs.h"
// The same checked image and actual allocator/registry/process/factory code,
// compiled without development executable mappings or process entry fixtures.
#include "process_memory_model.inc"
#include "page.h"
#include "application_authority.h"
#include "system_authority.h"
#include "usb_hardware_authority.h"
#include "terminal.h"
#include "ipc_internal.h"
#include "ipc_system_codec.h"
#include <orgos/system.h>
#include <orgos/ipc.h>
#include "../userspace/applications/console/system_commands.h"

static bool malformed_state, malformed_entries;
static char presentation[2048];
static size_t presentation_size;
static bool present(const char *bytes,size_t size) {
  assert(size<sizeof(presentation)-presentation_size);
  memcpy(presentation+presentation_size,bytes,size);
  presentation_size+=size; presentation[presentation_size]=0; return true;
}
orgos_ipc_result_t orgos_ipc_call(uint64_t endpoint,uint64_t operation,
    const void *request,size_t length,void *reply,size_t capacity) {
  assert(endpoint==IPC_ENDPOINT_SYSTEM);
  ipc_result_t r=ipc_process_observation(1,operation,request,length,reply,capacity);
  if (malformed_state && !r.status &&
      (operation==IPC_SYSTEM_PROCESS || operation==IPC_SYSTEM_PROCESS_SLOT)) {
    unsigned char *p=reply;
    memset(p+24,0,8);p[24]=IPC_SYSTEM_PROCESS_BLOCKED+1;
  }
  if (malformed_entries && !r.status && operation==IPC_SYSTEM_PROCESS) {
    unsigned char *p=reply;
    memset(p+80,0,8);p[80]=1;
  }
  return (orgos_ipc_result_t){r.status,r.length};
}

static bool fail_attachment, fail_release;
bool __real_user_space_attach(user_space_ref_t,process_ref_t,const user_space_t **);
bool __wrap_user_space_attach(user_space_ref_t owner,process_ref_t process,
    const user_space_t **space) {
  if (fail_attachment) { fail_attachment=false; return false; }
  return __real_user_space_attach(owner,process,space);
}
bool __real_page_free_run(paddr_t,unsigned int);
bool __wrap_page_free_run(paddr_t address,unsigned int pages) {
  if (fail_release) { fail_release=false; return false; }
  return __real_page_free_run(address,pages);
}

static void launch_checks(void) {
  page_stats_t before,after;
  assert(page_get_stats(&before));
  process_ref_t p;
  assert(el0_context_create_application(0,test_application(),&p)==PROCESS_OK);
  el0_context_info_t staged,now;
  exception_frame_t initial,frame;
  assert(el0_context_get_info(0,&staged) && staged.state==EL0_CONTEXT_STAGED &&
      staged.lifetime==EL0_INSTANCE_LIVE && !staged.resumptions &&
      !staged.entered_root && el0_context_live(p) && el0_context_owned_live(p));
  assert(el0_context_preparation_ready(p) && el0_context_space(p));
  assert(el0_context_get_frame(0,&initial));
  const user_space_t *space=el0_context_space(p);
  space->writable.alias[123]=0xa7;
  space->stack.alias[45]=0x59;
  paddr_t root=current_root;
  user_space_ref_t untouched={7,99};
  el0_syscall_request_t call;
  unsigned char byte=0;
  assert(!el0_context_resume(p) && !mmu_activate_process_space(p) &&
      !el0_context_execution_space(p,&untouched) && untouched.slot==7 &&
      untouched.generation==99 && current_root==root &&
      !el0_context_syscall_begin(0,&call) &&
      !el0_context_user_memory_ready(0) && !el0_context_memory_space(0) &&
      !user_memory_copy_from(0,&byte,EL0_STACK_VA,1));
  assert(el0_context_get_info(0,&now) && !memcmp(&staged,&now,sizeof(now)));
  assert(application_authority_grant(APPLICATION_GRANT_USB_POLICY,p) &&
      application_authority_grant(APPLICATION_GRANT_OBSERVATION,p) &&
      application_authority_grant(APPLICATION_GRANT_MIDI_POLICY,p) &&
      application_authority_grant(APPLICATION_GRANT_MIDI_PROVISION,p) &&
      system_irq_authority_grant(p) && system_audit_authority_grant(p) &&
      system_msi_authority_grant(p) && usb_hardware_authority_grant(p));
  native_rx_empty=false;
  assert(terminal_request_grant(p)); terminal_step();
  assert(terminal_get_info().state==TERMINAL_GRANT_PENDING);
  el0_context_reclaim_step();
  assert(application_authority_held(APPLICATION_GRANT_USB_POLICY,p) &&
      application_authority_held(APPLICATION_GRANT_OBSERVATION,p) &&
      application_authority_held(APPLICATION_GRANT_MIDI_POLICY,p) &&
      application_authority_held(APPLICATION_GRANT_MIDI_PROVISION,p) &&
      system_irq_authority_held(p) && system_audit_authority_held(p) &&
      system_msi_authority_held(p) && usb_hardware_authority_live(p.slot,p.instance));
  native_rx_empty=true; terminal_step();
  assert(terminal_get_info().state==TERMINAL_APPLICATION);
  // A failed foreground admission does not itself revoke healthy ownership.
  native_mappings_available=false; el0_context_reclaim_step();
  assert(application_authority_held(APPLICATION_GRANT_USB_POLICY,p));
  assert(el0_context_launch(p)==PROCESS_CORRUPT);
  native_mappings_available=true;
  assert(terminal_get_info().state==TERMINAL_APPLICATION);
  assert(el0_context_get_info(0,&now) && now.state==EL0_CONTEXT_STAGED &&
      !now.resumptions && !terminal_syscall_authorized(0));
  assert(el0_context_launch((process_ref_t){PROCESS_CAPACITY,p.instance})==PROCESS_REJECTED);
  assert(el0_context_launch((process_ref_t){0,0})==PROCESS_REJECTED);
  assert(el0_context_launch((process_ref_t){0,p.instance+1})==PROCESS_REJECTED);
  native_irq_enabled=false;
  assert(el0_context_launch(p)==PROCESS_UNAVAILABLE);
  native_irq_enabled=true;
  user_space_ref_t borrowed_owner; user_space_borrow_t borrow;
  assert(user_space_create(test_application(),USER_SPACE_APPLICATION,&borrowed_owner)==USER_SPACE_OK &&
      user_space_borrow(borrowed_owner,&borrow) && user_space_borrows_active());
  assert(el0_context_launch(p)==PROCESS_REJECTED);
  assert(mmu_activate_borrowed_space(borrow));
  paddr_t borrowed_root=current_root;
  assert(el0_context_launch(p)==PROCESS_REJECTED && current_root==borrowed_root);
  assert(mmu_restore_kernel_space());
  assert(user_space_return(borrow) && user_space_destroy(borrowed_owner)==USER_SPACE_OK);
  // Corrupt target ownership/topology: refuse without publishing READY.
  user_space_t *mutable=(user_space_t *)space;
  unsigned char *alias=mutable->stack.alias;
  mutable->stack.alias++;
  assert(el0_context_launch(p)==PROCESS_CORRUPT);
  assert(!application_authority_held(APPLICATION_GRANT_OBSERVATION,p));
  mutable->stack.alias=alias;
  unsigned int leaf=(EL0_APP_DATA_VA/4096)%MMU_TABLE_ENTRIES;
  uint64_t *entries=(uint64_t *)space->tables[4].entries;
  uint64_t descriptor=entries[leaf]; entries[leaf]=0;
  assert(el0_context_launch(p)==PROCESS_CORRUPT); entries[leaf]=descriptor;
  assert(el0_context_get_info(0,&now) && !memcmp(&staged,&now,sizeof(now)));
  assert(el0_context_launch(p)==PROCESS_OK && current_root==root && !native_entries);
  assert(el0_context_get_info(0,&now) && now.state==EL0_CONTEXT_READY &&
      !now.resumptions && !now.entered_root && now.instance==p.instance);
  assert(el0_context_get_frame(0,&frame) && !memcmp(&initial,&frame,sizeof(frame)) &&
      space->writable.alias[123]==0xa7 && space->stack.alias[45]==0x59);
  assert(el0_context_launch(p)==PROCESS_REJECTED);
  assert(native_retire(p) && terminal_get_info().state==TERMINAL_KERNEL);
  assert(!application_authority_held(APPLICATION_GRANT_OBSERVATION,p) &&
      !system_irq_authority_held(p) && !usb_hardware_authority_live(p.slot,p.instance));
  process_ref_t replacement,peer;
  assert(el0_context_create_application(0,test_application(),&replacement)==PROCESS_OK &&
      replacement.instance!=p.instance);
  assert(el0_context_set_execution_policy(replacement,EXECUTION_SUPERVISED));
  assert(el0_context_launch(p)==PROCESS_REJECTED && !el0_context_terminate(p));
  assert(!application_authority_held(APPLICATION_GRANT_OBSERVATION,replacement));
  assert(el0_context_create_application(1,test_application(),&peer)==PROCESS_OK &&
      el0_context_launch(peer)==PROCESS_OK);
  native_entry_enabled=true;
  native_user_tp_written=UINT64_C(0xfedcba9876543210);
  assert(el0_context_resume(peer) && el0_context_syscall_begin(1,&call));
  assert(!native_user_tp_seen);
  assert(el0_context_launch(replacement)==PROCESS_REJECTED);
  orgos_system_process_result_t observed=orgos_system_get_process(0,replacement.instance);
  assert(!observed.call.status && observed.result==IPC_SYSTEM_AVAILABLE &&
      observed.info.policy==IPC_SYSTEM_POLICY_SUPERVISED && observed.info.remaining_ticks==10000 &&
      !observed.info.execution_ticks && !observed.info.preemptions && !observed.info.timeouts &&
      observed.info.state==IPC_SYSTEM_PROCESS_STAGED && observed.info.live_application &&
      !observed.info.resumptions && observed.info.association_available);
  orgos_system_process_slot_result_t slot=orgos_system_get_process_slot(0);
  assert(!slot.call.status && slot.state==IPC_SYSTEM_PROCESS_STAGED &&
      slot.instance==replacement.instance && ipc_supervisor_context_code(EL0_CONTEXT_STAGED)==9);
  assert(console_system_process("list",present)==COMMAND_CONTINUE &&
      strstr(presentation,"STAGED"));
  malformed_state=true;
  assert(orgos_system_get_process(0,replacement.instance).call.bad_reply &&
      orgos_system_get_process_slot(0).call.bad_reply);
  malformed_state=false;
  malformed_entries=true;
  assert(orgos_system_get_process(0,replacement.instance).call.bad_reply);
  malformed_entries=false;
  assert(el0_context_syscall_complete(1,SYSCALL_OK,0));
  assert(el0_context_launch(replacement)==PROCESS_OK);
  native_user_tp_written=UINT64_C(0x89abcdef01234567);
  assert(el0_context_resume(replacement) && !native_user_tp_seen &&
      el0_context_syscall_begin(0,&call) && el0_context_syscall_complete(0,0,0));
  assert(el0_context_resume(peer) &&
      native_user_tp_seen==UINT64_C(0xfedcba9876543210) &&
      el0_context_syscall_begin(1,&call) && el0_context_syscall_complete(1,0,0));
  assert(native_retire(replacement) && native_retire(peer));
  assert(el0_context_create_application(0,test_application(),&replacement)==PROCESS_OK &&
      el0_context_launch(replacement)==PROCESS_OK && el0_context_resume(replacement) &&
      !native_user_tp_seen && el0_context_syscall_begin(0,&call) &&
      el0_context_syscall_complete(0,0,0) && native_retire(replacement));
  native_user_tp_written=0;
  puts("Opaque thread pointer capture/interleaving/reuse PASS");
  native_entry_enabled=false;
  // Never-entered termination retains its initial frame, no fabricated evidence.
  assert(el0_context_create_application(0,test_application(),&p)==PROCESS_OK &&
      el0_context_get_frame(0,&initial) &&
      application_authority_grant(APPLICATION_GRANT_USB_POLICY,p) &&
      application_authority_grant(APPLICATION_GRANT_OBSERVATION,p) &&
      application_authority_grant(APPLICATION_GRANT_MIDI_POLICY,p) &&
      application_authority_grant(APPLICATION_GRANT_MIDI_PROVISION,p) &&
      system_irq_authority_grant(p) && system_audit_authority_grant(p) &&
      system_msi_authority_grant(p) && usb_hardware_authority_grant(p) &&
      terminal_request_grant(p));
  native_rx_empty=false;
  assert(el0_context_terminate(p)); el0_context_reclaim_step();
  assert(!application_authority_held(APPLICATION_GRANT_OBSERVATION,p) &&
      !application_authority_held(APPLICATION_GRANT_USB_POLICY,p) &&
      !application_authority_held(APPLICATION_GRANT_MIDI_POLICY,p) &&
      !application_authority_held(APPLICATION_GRANT_MIDI_PROVISION,p) &&
      !system_irq_authority_held(p) && !system_audit_authority_held(p) &&
      !system_msi_authority_held(p) && !usb_hardware_authority_live(p.slot,p.instance) &&
      el0_context_get_info(0,&now) && !now.resumptions &&
      now.reclamation==INSTANCE_RECLAIM_PENDING && !now.completion_reason);
  el0_context_fault_t fault; el0_context_timeout_t timeout;
  assert(!el0_context_get_fault(p,&fault) && !el0_context_get_timeout(p,&timeout) &&
      el0_context_get_frame(0,&frame) && !memcmp(&initial,&frame,sizeof(frame)) &&
      el0_context_destroy(p)==PROCESS_REJECTED && el0_context_launch(p)==PROCESS_REJECTED);
  native_rx_empty=true; el0_context_reclaim_step();
  assert(el0_context_destroy(p)==PROCESS_OK);
  assert(page_get_stats(&after) && !memcmp(&before,&after,sizeof(before)));
  puts("Staged admission: launch/claims/authority/terminal/corruption/reuse/lifetime PASS");
}

int main(void) {
  assert(process_mapping_checks()==0);
  launch_checks();
  native_factory_registry_init();
  for(unsigned int n=0;n<PROCESS_CAPACITY;n++)assert(el0_context_empty(n));
  physmem_map_t map={.bank_count=1,.reservation_count=1,
    .banks={{0,0x350000}},.reservations={{0,0x310000,PHYSMEM_RESERVED_KERNEL}}};
  assert(page_init(&map));page_stats_t before,after;
  assert(page_get_stats(&before));
  user_space_ref_t a,b;
  user_space_ref_t unavailable={7,99};
  assert(user_space_create(test_application(),USER_SPACE_DIAGNOSTIC,&unavailable)==USER_SPACE_REJECTED &&
      unavailable.slot==7 && unavailable.generation==99);
  assert(user_space_create(test_application(),USER_SPACE_APPLICATION,&a)==USER_SPACE_OK && user_space_create(test_application(),USER_SPACE_APPLICATION,&b)==USER_SPACE_OK);
  user_space_borrow_t x,y;
  assert(user_space_borrow(a,&x) && user_space_borrow(b,&y));
  mmu_descriptor_info_t info;
  assert(!x.space->diagnostic.executable &&
      mmu_space_inspect(x.space->space,x.space->diagnostic.range.start,&info) &&
      info.kind==MMU_DESC_UNMAPPED && kernel_user_valid(x.space));
  assert(mmu_activate_borrowed_space(x) && user_space_mapping_probe(x,y));
  assert(mmu_restore_kernel_space());
  assert(user_space_return(x) && user_space_return(y));
  assert(user_space_destroy(a)==USER_SPACE_OK && user_space_destroy(b)==USER_SPACE_OK);
  assert(page_get_stats(&after) && !memcmp(&before,&after,sizeof(before)));
  assert(kernel_roots_current()->count==KERNEL_PERMANENT_ROOTS && mmu_kernel_valid());
  process_ref_t processes[PROCESS_CAPACITY];
  for (unsigned int n=0;n<PROCESS_CAPACITY;n++) {
    const application_t *application=application_catalogue_at(n%application_catalogue_count());
    assert(el0_context_create_application(n,application,&processes[n])==PROCESS_OK);
    const user_space_t *space=el0_context_space(processes[n]);
    exception_frame_t frame;
    assert(space && space->image==&application->image && !space->diagnostic.executable &&
        el0_context_get_frame(n,&frame) && frame.elr==application->image.entry &&
        !memcmp(space->writable.alias,application->image.data_template,application->image.data_size));
  }
  assert(kernel_roots_current()->count==KERNEL_PERMANENT_ROOTS+PROCESS_CAPACITY);
  assert(user_space_create(test_application(),USER_SPACE_APPLICATION,&unavailable)==USER_SPACE_UNAVAILABLE);
  for (unsigned int n=0;n<PROCESS_CAPACITY;n++) {
    const user_space_t *space=el0_context_space(processes[n]);
    assert(el0_context_launch(processes[n])==PROCESS_OK);
    assert(mmu_activate_process_space(processes[n]));
    assert(mmu_space_inspect(space->space,space->diagnostic.range.start,&info) &&
        info.kind==MMU_DESC_UNMAPPED && kernel_user_valid(space));
    assert(mmu_restore_kernel_space());
  }
  for (unsigned int n=0;n<PROCESS_CAPACITY;n++) assert(native_retire(processes[n]));
  process_ref_t replacement;
  assert(el0_context_create_application(0,test_application(),&replacement)==PROCESS_OK);
  assert(replacement.instance!=processes[0].instance);
  assert(!el0_context_associated(processes[0]) && !el0_context_resume(processes[0]));
  assert(el0_context_destroy(processes[0])==PROCESS_REJECTED);
  assert(native_retire(replacement));
  // Leave fewer than ten free pages: partial construction must roll back.
  paddr_t held;
  page_stats_t exhausted, rolled_back;
  assert(page_alloc_run(56,1,&held) && page_get_stats(&exhausted));
  process_ref_t failed={7,99};
  assert(el0_context_create_application(0,test_application(),&failed)!=PROCESS_OK);
  assert(failed.slot==7 && failed.instance==99 && el0_context_empty(0));
  assert(page_get_stats(&rolled_back) &&
      !memcmp(&exhausted,&rolled_back,sizeof(exhausted)));
  assert(page_free_run(held,56));
  assert(page_get_stats(&after) && !memcmp(&before,&after,sizeof(before)));
  printf("Production configured capacity %u: full process construction/selection/release PASS\n",PROCESS_CAPACITY);
  puts("Production factory: actual construction/probes/release, diagnostic RX excluded PASS");
  // Failed attachment with uncertain rollback must retain/quarantine backing.
  process_ref_t untouched={7,99};
  fail_attachment=fail_release=true;
  assert(el0_context_create_application(0,test_application(),&untouched)==PROCESS_CORRUPT);
  el0_context_info_t quarantined;
  assert(untouched.slot==7 && untouched.instance==99 &&
      el0_context_get_info(0,&quarantined) &&
      quarantined.state==EL0_CONTEXT_QUARANTINED && quarantined.space_corrupt &&
      !quarantined.instance && !el0_context_empty(0));
  native_accounting_expect(0,0,10,0);
  puts("Creation rollback: uncertain release retains quarantined owner/accounting PASS");
}
