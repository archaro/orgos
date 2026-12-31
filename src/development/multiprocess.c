#include "development.h"
#include "development_procedures.h"
#include "execution_watchdog_diag.h"
#include "console_output.h"
#include "kernel_address.h"
#include "kernel_roots.h"
#include "mmu.h"
#include "page.h"
#include "syscall.h"
#include "syscall_abi.h"
#include "terminal.h"
#include "timer.h"
#include "string.h"

// Fixed finite experiment. Each call performs at most one explicit entry;
// the normal outer loop services hardware and reclamation between calls.
static enum { INITIAL, AUDIT_EMPTY, CREATE_CONSOLE, AUDIT_ONE, CREATE_REST,
  CHECK_FULL, AUDIT_FULL, GRANT, RUN_ORDINARY, AUDIT_RETAINED, DESTROY_NORMAL,
  CREATE_FAULT, RUN_FAULT, DESTROY_FAULT, CREATE_WATCHDOG, RUN_WATCHDOG,
  DESTROY_WATCHDOG, CREATE_REPLACEMENT, RUN_REPLACEMENT, SURVIVOR,
  CLEANUP, DONE } phase;
static process_ref_t processes[PROCESS_CAPACITY], stale;
static page_stats_t baseline;
static bool passed=true;
static unsigned int cursor, audits, continued;
static uint64_t began, audit_us[4], max_step_us;
static paddr_t reused_root, reused_data, reused_stack;
static unsigned int context_calls[PROCESS_CAPACITY], echo_calls[PROCESS_CAPACITY];
static el0_context_fault_t fault;
static el0_context_timeout_t timeout;
static exception_frame_t frames[PROCESS_CAPACITY];
static el0_context_info_t observations[PROCESS_CAPACITY];
static unsigned char saved_data[PROCESS_CAPACITY][EL0_APP_DATA_BYTES];
static unsigned char saved_stack[PROCESS_CAPACITY][EL0_STACK_BYTES];
#define CONSOLE_SLOT 1U
#define HIGH_SLOT (PROCESS_CAPACITY-1U)

static bool initialized(const user_space_t *space) {
  const application_image_t *image=space->image;
  uint64_t offset=image->data_start-image->writable.start;
  for (unsigned int n=0;n<EL0_APP_DATA_BYTES;n++) {
    unsigned char expected=n>=offset && n-offset<image->data_size ?
        image->data_template[n-offset] : 0;
    if (space->writable.alias[n]!=expected) return false;
  }
  for (unsigned int n=0;n<EL0_STACK_BYTES;n++)
    if (space->stack.alias[n]) return false;
  return true;
}
static bool create(unsigned int slot,unsigned int fixture) {
  const application_t *application=application_catalogue_lookup(
      slot==CONSOLE_SLOT ? APPLICATION_CONSOLE : APPLICATION_DIAGNOSTIC);
  process_result_t result=fixture==1 ? el0_context_create_console_fault_fixture(
      slot,application,&processes[slot]) : fixture==2 ?
      el0_context_create_watchdog_fixture(slot,application,&processes[slot]) :
      el0_context_create_fatal_application(slot,application,&processes[slot]);
  const user_space_t *space=el0_context_space(processes[slot]);
  if (result==PROCESS_OK) context_calls[slot]=echo_calls[slot]=0;
  return result==PROCESS_OK && space && initialized(space);
}
static bool full_valid(void) {
  const kernel_roots_t *roots=kernel_roots_current();
  if (!roots || roots->count!=KERNEL_PERMANENT_ROOTS+PROCESS_CAPACITY)
    return false;
  for (unsigned int n=0;n<PROCESS_CAPACITY;n++) {
    const user_space_t *a=el0_context_space(processes[n]);
    exception_frame_t frame;
    mmu_descriptor_info_t text,constants;
    paddr_t text_pa,constant_pa;
    if (!a || !el0_context_get_frame(n,&frame) || frame.elr!=a->image->entry ||
        !kernel_pointer_physical(a->image->text.backing,4096,&text_pa) ||
        !kernel_pointer_physical(a->image->constants.backing,4096,&constant_pa) ||
        !mmu_space_inspect(a->space,a->image->text.start,&text) ||
        !mmu_space_inspect(a->space,a->image->constants.start,&constants) ||
        text.physical_address!=text_pa || constants.physical_address!=constant_pa ||
        text.access_permissions!=3 || text.uxn || constants.access_permissions!=3 ||
        !constants.uxn) return false;
    for (unsigned int m=0;m<n;m++) {
      const user_space_t *b=el0_context_space(processes[m]);
      bool same=n!=CONSOLE_SLOT && m!=CONSOLE_SLOT;
      if (!b || (a->image==b->image)!=same ||
          a->image->text.start!=b->image->text.start ||
          a->image->constants.start!=b->image->constants.start ||
          (a->image->text.backing==b->image->text.backing)!=same ||
          (a->image->constants.backing==b->image->constants.backing)!=same ||
          a->writable.alias==b->writable.alias || a->stack.alias==b->stack.alias)
        return false;
      for (unsigned int t=0;t<KERNEL_USER_TABLES;t++)
        for (unsigned int u=0;u<KERNEL_USER_TABLES;u++)
          if (a->tables[t].physical==b->tables[u].physical) return false;
    }
  }
  page_stats_t before,after;
  process_ref_t untouched={PROCESS_CAPACITY,99};
  user_space_ref_t owner={PROCESS_CAPACITY,99};
  if (!page_get_stats(&before) ||
      el0_context_create_fatal_application(0,development_application(),&untouched)!=PROCESS_REJECTED ||
      el0_context_create_fatal_application(PROCESS_CAPACITY,development_application(),&untouched)!=PROCESS_REJECTED ||
      untouched.slot!=PROCESS_CAPACITY || untouched.instance!=99 ||
      user_space_create(development_application(),USER_SPACE_APPLICATION,&owner)!=USER_SPACE_UNAVAILABLE ||
      owner.slot!=PROCESS_CAPACITY || owner.generation!=99 || !page_get_stats(&after))
    return false;
  return !memcmp(&before,&after,sizeof(before)) && mmu_kernel_valid();
}
static bool enter(unsigned int slot,bool ordinary) {
  for (unsigned int peer=0;peer<PROCESS_CAPACITY;peer++) {
    if (peer==slot || !el0_context_associated(processes[peer])) continue;
    const user_space_t *other=el0_context_space(processes[peer]);
    if (!other || !el0_context_get_frame(peer,&frames[peer]) ||
        !el0_context_get_info(peer,&observations[peer])) return false;
    memcpy(saved_data[peer],other->writable.alias,EL0_APP_DATA_BYTES);
    memcpy(saved_stack[peer],other->stack.alias,EL0_STACK_BYTES);
  }
  if (!syscall_resume(processes[slot])) return false;
  for (unsigned int peer=0;peer<PROCESS_CAPACITY;peer++) {
    if (peer==slot || !el0_context_associated(processes[peer])) continue;
    const user_space_t *other=el0_context_space(processes[peer]);
    exception_frame_t after;el0_context_info_t now;
    if (!other || !el0_context_get_frame(peer,&after) ||
        !el0_context_get_info(peer,&now) || memcmp(&frames[peer],&after,sizeof(after)) ||
        memcmp(&observations[peer],&now,sizeof(now)) ||
        memcmp(saved_data[peer],other->writable.alias,EL0_APP_DATA_BYTES) ||
        memcmp(saved_stack[peer],other->stack.alias,EL0_STACK_BYTES)) return false;
  }
  if (ordinary && slot!=CONSOLE_SLOT) {
    exception_frame_t frame;
    if (!el0_context_get_frame(slot,&frame)) return false;
    if (frame.x[8]==SYSCALL_GET_CONTEXT_ID) {
      if (frame.x[0]!=SYSCALL_OK || frame.x[1]!=slot) return false;
      context_calls[slot]++;
    } else if (frame.x[8]==SYSCALL_IPC_CALL) {
      if (frame.x[0]!=SYSCALL_OK || frame.x[1]!=sizeof("OrgOS")) return false;
      echo_calls[slot]++;
    }
  }
  return true;
}
static bool completed(unsigned int slot) {
  el0_context_info_t info;
  return el0_context_get_info(slot,&info) &&
      info.lifetime==EL0_INSTANCE_TERMINATED &&
      info.completion_reason==EL0_COMPLETION_APPLICATION_EXIT && !info.exit_status &&
      el0_context_info_switch_valid(&info) && info.stack_mapping.valid && context_calls[slot] &&
      echo_calls[slot];
}
static bool destroy(unsigned int slot) {
  el0_context_info_t info;
  if (!el0_context_get_info(slot,&info) || info.reclamation!=INSTANCE_RECLAIM_COMPLETE)
    return false;
  return el0_context_destroy(processes[slot])==PROCESS_OK;
}
static bool audit(unsigned int index) {
  uint64_t start=timer_now_us();
  passed=mmu_kernel_valid() && passed;
  audit_us[index]+=timer_now_us()-start;
  return ++audits==8;
}
static bool replacement_valid(void) {
  const user_space_t *space=el0_context_space(processes[HIGH_SLOT]);
  return space && space->space->root_physical==reused_root &&
      space->writable.physical.start==reused_data &&
      space->stack.physical.start==reused_stack &&
      processes[HIGH_SLOT].instance!=stale.instance && !el0_context_associated(stale) &&
      !el0_context_resume(stale) && !el0_context_terminate(stale) &&
      el0_context_destroy(stale)==PROCESS_REJECTED;
}
static void cancel(void) {
  passed=false;phase=CLEANUP;
  for (unsigned int n=0;n<PROCESS_CAPACITY;n++)
    if (el0_context_associated(processes[n])) el0_context_terminate(processes[n]);
}
static bool step(void) {
  if (phase==DONE) return true;
  if (phase==INITIAL) {
    for (unsigned int n=0;n<PROCESS_CAPACITY;n++)
      if (!el0_context_empty(n)) {phase=DONE;return true;}
    if (PROCESS_CAPACITY<4 || !page_get_stats(&baseline)) {
      console_puts("Multiprocess procedure: REFUSED (capacity/initial accounting)\n");
      phase=DONE;return true;
    }
    began=timer_now_us();phase=AUDIT_EMPTY;return false;
  }
  if (phase!=CLEANUP && timer_now_us()-began>30000000ULL) cancel();
  if (phase==AUDIT_EMPTY || phase==AUDIT_ONE || phase==AUDIT_FULL || phase==AUDIT_RETAINED) {
    unsigned int index=phase==AUDIT_EMPTY ? 0 : phase==AUDIT_ONE ? 1 : phase==AUDIT_FULL ? 2 : 3;
    if (!audit(index)) return false;
    audits=0;
    phase=index==0 ? CREATE_CONSOLE : index==1 ? CREATE_REST : index==2 ? GRANT : DESTROY_NORMAL;
    return false;
  }
  if (phase==CREATE_CONSOLE) {
    if (!create(CONSOLE_SLOT,0)) cancel();else phase=AUDIT_ONE;
    return false;
  }
  if (phase==CREATE_REST) {
    if (cursor==CONSOLE_SLOT) cursor++;
    if (cursor==PROCESS_CAPACITY) {phase=CHECK_FULL;return false;}
    if (!create(cursor++,0)) cancel();
    return false;
  }
  if (phase==CHECK_FULL) {
    if (!full_valid()) cancel();
    else {phase=AUDIT_FULL;console_printf("Multiprocess: %u ordinary processes admitted; full-capacity refusal PASS.\n",PROCESS_CAPACITY);}
    return false;
  }
  if (phase==GRANT) {
    if (terminal_get_info().state==TERMINAL_KERNEL && !terminal_request_grant(processes[CONSOLE_SLOT])) cancel();
    else if (terminal_get_info().state==TERMINAL_APPLICATION) {
      for (unsigned int n=0;n<PROCESS_CAPACITY;n++)
        if (el0_context_launch(processes[n])!=PROCESS_OK) {cancel();return false;}
      phase=RUN_ORDINARY;cursor=0;
    }
    return false;
  }
  if (phase==RUN_ORDINARY) {
    bool all=true;
    for (unsigned int n=0;n<PROCESS_CAPACITY;n++) if (n!=CONSOLE_SLOT) all &= completed(n);
    if (all) {phase=AUDIT_RETAINED;return false;}
    el0_context_info_t info;el0_context_get_info(cursor,&info);
    if (info.lifetime==EL0_INSTANCE_TERMINATED) {
      if (!completed(cursor)) cancel();
    } else if (!enter(cursor,true)) cancel();
    cursor=(cursor+1U)%PROCESS_CAPACITY;return false;
  }
  if (phase==DESTROY_NORMAL || phase==DESTROY_FAULT || phase==DESTROY_WATCHDOG) {
    if (!destroy(HIGH_SLOT)) return false;
    phase=phase==DESTROY_NORMAL ? CREATE_FAULT : phase==DESTROY_FAULT ? CREATE_WATCHDOG : CREATE_REPLACEMENT;
    return false;
  }
  if (phase==CREATE_FAULT || phase==CREATE_WATCHDOG || phase==CREATE_REPLACEMENT) {
    unsigned int fixture=phase==CREATE_FAULT ? 1 : phase==CREATE_WATCHDOG ? 2 : 0;
    if (!create(HIGH_SLOT,fixture) || !replacement_valid() ||
        el0_context_launch(processes[HIGH_SLOT])!=PROCESS_OK) cancel();
    else phase=fixture==1 ? RUN_FAULT : fixture==2 ? RUN_WATCHDOG : RUN_REPLACEMENT;
    return false;
  }
  if (phase==RUN_FAULT || phase==RUN_WATCHDOG) {
    bool watchdog=phase==RUN_WATCHDOG;
    if (!enter(HIGH_SLOT,false) ||
        (watchdog ? !el0_context_get_timeout(processes[HIGH_SLOT],&timeout) :
         !el0_context_get_fault(processes[HIGH_SLOT],&fault))) {cancel();return false;}
    const execution_evidence_t *e=watchdog ? &timeout.evidence : &fault.evidence;
    if (!e->captured || !e->finalized || !e->continuation_valid ||
        e->process.slot!=HIGH_SLOT || e->process.instance!=processes[HIGH_SLOT].instance ||
        memcmp(&e->image,&development_application()->image.identity,sizeof(e->image))) cancel();
    else phase=watchdog ? DESTROY_WATCHDOG : DESTROY_FAULT;
    return false;
  }
  if (phase==RUN_REPLACEMENT) {
    if (completed(HIGH_SLOT)) {phase=SURVIVOR;return false;}
    if (!enter(HIGH_SLOT,true)) cancel();
    return false;
  }
  if (phase==SURVIVOR) {
    if (!el0_context_live(processes[CONSOLE_SLOT]) || !enter(CONSOLE_SLOT,false) ||
        !fault.evidence.finalized || !timeout.evidence.finalized ||
        el0_context_associated(fault.evidence.process) ||
        el0_context_associated(timeout.evidence.process)) cancel();
    else if (++continued==8) {
      el0_context_terminate(processes[CONSOLE_SLOT]);phase=CLEANUP;
    }
    return false;
  }
  bool complete=true;
  for (unsigned int n=0;n<PROCESS_CAPACITY;n++) {
    if (!el0_context_associated(processes[n])) continue;
    el0_context_info_t info;el0_context_get_info(n,&info);
    if (info.lifetime!=EL0_INSTANCE_TERMINATED) {el0_context_terminate(processes[n]);complete=false;continue;}
    if (!destroy(n)) complete=false;
  }
  if (!complete || terminal_get_info().state!=TERMINAL_KERNEL) return false;
  page_stats_t after;
  passed=passed && continued==8 && page_get_stats(&after) && !memcmp(&after,&baseline,sizeof(after));
  for (unsigned int n=0;n<4;n++) console_printf("Multiprocess full audit, 8 calls, occupancy %s us: %llu\n",
      n==0 ? "empty" : n==1 ? "one" : n==2 ? "full live" : "full retained",(unsigned long long)audit_us[n]);
  console_printf("Explicit multiprocess creation/dispatch/isolation/reuse/reclamation: %s\n",passed ? "PASS" : "FAIL");
  console_printf("Multiprocess foreground step maximum us: %llu\n",(unsigned long long)max_step_us);
  phase=DONE;return true;
}
bool development_multiprocess_step(void) {
  // Capture the high process backing before its first destruction.
  if (phase==AUDIT_RETAINED && !audits) {
    const user_space_t *s=el0_context_space(processes[HIGH_SLOT]);
    if (!s) cancel();
    else {stale=processes[HIGH_SLOT];reused_root=s->space->root_physical;
      reused_data=s->writable.physical.start;reused_stack=s->stack.physical.start;}
  }
  uint64_t start=timer_now_us();
  bool finished=step();
  uint64_t elapsed=timer_now_us()-start;
  if (elapsed>max_step_us) max_step_us=elapsed;
  return finished;
}
