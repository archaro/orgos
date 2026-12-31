#include "execution_watchdog_diag.h"
#include "development.h"
#include "development_procedures.h"
#include "application_authority.h"
#include "system_authority.h"
#include "usb_hardware_authority.h"
#include "terminal.h"
#include "syscall.h"
#include "syscall_abi.h"
#include "mmu.h"
#include "console_output.h"
#include "timer.h"
#include "string.h"

// Fixed boot-only acceptance. References and snapshots are diagnostic oracles;
// process, grant, terminal and cleanup ownership remain in production mechanisms.
static enum { INITIAL, RECLAIM_FIRST, HANDOVER, FIRST_ENTRY, RUN, CLEANUP, DONE } phase;
static process_ref_t process, old, peer;
static bool passed=true;
static uint64_t since;
static exception_frame_t initial;
static unsigned char data[EL0_APP_DATA_BYTES], stack[EL0_STACK_BYTES];

static bool staged(process_ref_t p) {
  el0_context_info_t i;
  return el0_context_get_info(p.slot,&i) && i.instance==p.instance &&
      i.state==EL0_CONTEXT_STAGED && i.lifetime==EL0_INSTANCE_LIVE &&
      !i.resumptions && !i.entered_root && el0_context_owned_live(p) &&
      !el0_context_user_memory_ready(p.slot);
}
static bool grants(process_ref_t p) {
  return application_authority_grant(APPLICATION_GRANT_USB_POLICY,p) &&
      application_authority_grant(APPLICATION_GRANT_OBSERVATION,p) &&
      system_irq_authority_grant(p) && system_audit_authority_grant(p) &&
      application_authority_grant(APPLICATION_GRANT_MIDI_POLICY,p) &&
      system_msi_authority_grant(p) && usb_hardware_authority_grant(p) &&
      application_authority_grant(APPLICATION_GRANT_MIDI_PROVISION,p);
}
static bool held(process_ref_t p) {
  return application_authority_held(APPLICATION_GRANT_USB_POLICY,p) &&
      application_authority_held(APPLICATION_GRANT_OBSERVATION,p) &&
      system_irq_authority_held(p) && system_audit_authority_held(p) &&
      application_authority_held(APPLICATION_GRANT_MIDI_POLICY,p) &&
      system_msi_authority_held(p) && usb_hardware_authority_live(p.slot,p.instance) &&
      application_authority_held(APPLICATION_GRANT_MIDI_PROVISION,p);
}
static bool terminal_owned(process_ref_t p) {
  terminal_info_t t=terminal_get_info();
  return t.state==TERMINAL_APPLICATION && t.context_id==p.slot && t.instance==p.instance;
}
static void cancel(void) {
  passed=false;
  if (el0_context_associated(process)) el0_context_terminate(process);
  if (el0_context_associated(peer)) el0_context_terminate(peer);
  phase=CLEANUP;since=timer_now_us();
}
static bool destroy(process_ref_t p) {
  if (!p.instance || !el0_context_associated(p)) return true;
  el0_context_info_t i;
  return el0_context_get_info(p.slot,&i) && i.lifetime==EL0_INSTANCE_TERMINATED &&
      i.reclamation==INSTANCE_RECLAIM_COMPLETE && el0_context_destroy(p)==PROCESS_OK;
}
bool development_staged_step(void) {
  if (phase==DONE) return true;
  if (phase!=INITIAL && phase!=CLEANUP && timer_now_us()-since>=5000000ULL)
    cancel();
  if (phase==INITIAL) {
    for (unsigned int n=0;n<PROCESS_CAPACITY;n++)
      if (!el0_context_empty(n)) {
        console_puts("Staged admission: REFUSED (EMPTY population required).\n");
        phase=DONE;return true;
      }
    if (PROCESS_CAPACITY<2) {cancel();return false;}
    extern char __el0_text_start[];
    exception_frame_t diagnostic={.elr=(uintptr_t)__el0_text_start,
        .sp=EL0_STACK_TOP,.sp_el0=EL0_STACK_TOP};
    el0_context_info_t d;
    if (el0_context_create_diagnostic(1,
        application_catalogue_lookup(APPLICATION_DIAGNOSTIC),&diagnostic,&peer)!=PROCESS_OK ||
        !el0_context_get_info(1,&d) || d.state!=EL0_CONTEXT_READY ||
        el0_context_launch(peer)!=PROCESS_REJECTED ||
        application_authority_grant(APPLICATION_GRANT_OBSERVATION,peer) ||
        !el0_context_terminate(peer) || !destroy(peer)) {cancel();return false;}
    peer=(process_ref_t){0};
    if (el0_context_create_fatal_application(0,
        application_catalogue_lookup(APPLICATION_DIAGNOSTIC),&process)!=PROCESS_OK) {
      cancel();return false;
    }
    since=timer_now_us();
    paddr_t root=mmu_current_root();
    el0_syscall_request_t call;
    if (!staged(process) || el0_context_resume(process) ||
        mmu_activate_process_space(process) || mmu_current_root()!=root ||
        el0_context_syscall_begin(process.slot,&call) || !grants(process) ||
        !terminal_request_grant(process) ||
        terminal_get_info().state!=TERMINAL_GRANT_PENDING || !staged(process)) {
      cancel();return false;
    }
    // Terminate while the receive epoch is still pending: no trap is invented.
    old=process;
    if (!el0_context_terminate(process) || held(process) ||
        el0_context_launch(process)!=PROCESS_REJECTED) {cancel();return false;}
    phase=RECLAIM_FIRST;return false;
  }
  if (phase==RECLAIM_FIRST) {
    if (!destroy(process)) return false;
    if (el0_context_create_fatal_application(0,application_catalogue_lookup(APPLICATION_DIAGNOSTIC),
        &process)!=PROCESS_OK || process.instance==old.instance || !staged(process) ||
        held(process) || el0_context_launch(old)!=PROCESS_REJECTED ||
        el0_context_terminate(old) || !grants(process) || !terminal_request_grant(process) ||
        el0_context_create_fatal_application(1,application_catalogue_lookup(APPLICATION_DIAGNOSTIC),
            &peer)!=PROCESS_OK || !staged(peer)) {cancel();return false;}
    phase=HANDOVER;since=timer_now_us();return false;
  }
  if (phase==HANDOVER) {
    if (!staged(process) || !held(process) || !staged(peer)) {cancel();return false;}
    if (!terminal_owned(process)) return false;
    const user_space_t *space=el0_context_space(process);
    exception_frame_t after; el0_context_info_t i;
    if (!space || !el0_context_get_frame(process.slot,&initial)) {cancel();return false;}
    memcpy(data,space->writable.alias,sizeof(data));
    memcpy(stack,space->stack.alias,sizeof(stack));
    if (el0_context_launch(process)!=PROCESS_OK ||
        el0_context_launch(process)!=PROCESS_REJECTED ||
        !el0_context_get_info(process.slot,&i) || i.state!=EL0_CONTEXT_READY || i.resumptions ||
        !el0_context_get_frame(process.slot,&after) || memcmp(&initial,&after,sizeof(after)) ||
        memcmp(data,space->writable.alias,sizeof(data)) ||
        memcmp(stack,space->stack.alias,sizeof(stack))) {cancel();return false;}
    phase=FIRST_ENTRY;return false;
  }
  if (phase==FIRST_ENTRY) {
    el0_syscall_request_t call;
    if (!el0_context_resume(process) || !el0_context_syscall_begin(process.slot,&call)) {
      cancel();return false;
    }
    bool valid=call.operation==SYSCALL_NOP &&
        el0_context_launch(peer)==PROCESS_REJECTED && staged(peer);
    if (!el0_context_syscall_complete(process.slot,SYSCALL_OK,0)) {
      console_puts("Staged admission: FAIL (claim retained; stop procedure).\n");
      phase=DONE;return true;
    }
    if (!valid || !el0_context_terminate(peer)) {cancel();return false;}
    phase=RUN;return false;
  }
  if (phase==RUN) {
    el0_context_info_t i;
    if (!el0_context_get_info(process.slot,&i)) {cancel();return false;}
    if (i.lifetime==EL0_INSTANCE_TERMINATED) {
      if (i.completion_reason!=EL0_COMPLETION_APPLICATION_EXIT || i.exit_status)
        passed=false;
      phase=CLEANUP;since=timer_now_us();return false;
    }
    if (!syscall_resume(process)) cancel();
    return false;
  }
  bool cleaned=destroy(process) && destroy(peer);
  if (!cleaned && timer_now_us()-since<5000000ULL) return false;
  user_space_accounting_t accounting;
  bool empty=user_space_get_accounting(&accounting) && !accounting.pages;
  console_printf("Staged admission/launch: %s; preparation, pending-epoch termination, "
      "exact reuse, claim exclusion, unmodified launch and ordinary EXIT.\n",
      passed && cleaned && empty ? "PASS" : "FAIL (retained ownership if cleanup blocked)");
  phase=DONE;return true;
}
