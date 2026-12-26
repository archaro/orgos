#include "development.h"
#include "development_procedures.h"
#include "console_output.h"
#include "kernel_address.h"
#include "mmu.h"
#include "page.h"
#include "syscall.h"
#include "terminal.h"
#include "timer.h"
#include "string.h"

// One explicit foreground entry per call; main services hardware/reclamation
// between calls. No scheduling or alternate production execution mechanism.
static enum { INITIAL, GRANT, RUNNING, SURVIVOR, CLEANUP, DONE } phase;
static process_ref_t processes[2];
static page_stats_t baseline;
static bool passed=true;
static unsigned int turn, continued;
static uint64_t began;
static unsigned char saved_data[EL0_APP_DATA_BYTES],saved_stack[EL0_STACK_BYTES];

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
static bool pair_valid(void) {
  const user_space_t *a=el0_context_space(processes[0]);
  const user_space_t *b=el0_context_space(processes[1]);
  if (!a || !b || a->image==b->image ||
      a->image->text.start!=b->image->text.start ||
      a->image->constants.start!=b->image->constants.start ||
      a->writable.alias==b->writable.alias || a->stack.alias==b->stack.alias ||
      !initialized(a) || !initialized(b)) return false;
  const user_space_t *spaces[]={a,b};
  for (unsigned int n=0;n<2;n++) {
    const user_space_t *space=spaces[n];
    exception_frame_t frame;
    mmu_descriptor_info_t text,constants;
    paddr_t text_pa,constant_pa;
    if (!el0_context_get_frame(n,&frame) || frame.elr!=space->image->entry ||
        !kernel_pointer_physical(space->image->text.backing,4096,&text_pa) ||
        !kernel_pointer_physical(space->image->constants.backing,4096,&constant_pa) ||
        !mmu_space_inspect(space->space,space->image->text.start,&text) ||
        !mmu_space_inspect(space->space,space->image->constants.start,&constants) ||
        text.physical_address!=text_pa || constants.physical_address!=constant_pa ||
        text.access_permissions!=3 || text.uxn || constants.access_permissions!=3 ||
        !constants.uxn) return false;
  }
  for (unsigned int t=0;t<KERNEL_USER_TABLES;t++)
    if (a->tables[t].physical==b->tables[t].physical) return false;
  return a->image->text.backing!=b->image->text.backing &&
      a->image->constants.backing!=b->image->constants.backing;
}
static bool enter(unsigned int slot) {
  unsigned int peer=1U-slot;
  const user_space_t *other=el0_context_space(processes[peer]);
  exception_frame_t before,after;
  el0_context_info_t old,now;
  if (other) {
    el0_context_get_frame(peer,&before);el0_context_get_info(peer,&old);
    memcpy(saved_data,other->writable.alias,sizeof(saved_data));
    memcpy(saved_stack,other->stack.alias,sizeof(saved_stack));
  }
  if (!syscall_resume(processes[slot])) return false;
  if (!other) return true;
  el0_context_get_frame(peer,&after);el0_context_get_info(peer,&now);
  return !memcmp(&before,&after,sizeof(before)) && !memcmp(&old,&now,sizeof(old)) &&
      !memcmp(saved_data,other->writable.alias,sizeof(saved_data)) &&
      !memcmp(saved_stack,other->stack.alias,sizeof(saved_stack));
}
static void cancel(void) {
  passed=false;phase=CLEANUP;
  for (unsigned int n=0;n<2;n++)
    if (el0_context_associated(processes[n])) el0_context_terminate(processes[n]);
}
bool development_mixed_images_step(void) {
  if (phase==DONE) return true;
  if (phase==INITIAL) {
    began=timer_now_us();
    if (!el0_context_empty(0) || !el0_context_empty(1) ||
        !page_get_stats(&baseline)) {
      console_puts("Mixed-image procedure: REFUSED (initial state/accounting)\n");
      passed=false;phase=DONE;return true;
    }
    passed=el0_context_create_application(0,
        application_catalogue_lookup(APPLICATION_DIAGNOSTIC),&processes[0])==PROCESS_OK;
    passed=passed && el0_context_create_application(1,
        application_catalogue_lookup(APPLICATION_CONSOLE),&processes[1])==PROCESS_OK;
    if (!passed || !pair_valid() || !terminal_request_grant(processes[1])) {
      cancel();return false;
    }
    console_puts("Mixed images: two independent ordinary images admitted; "
        "console terminal grant is explicit.\n");
    phase=GRANT;return false;
  }
  if (phase!=CLEANUP && timer_now_us()-began>5000000) cancel();
  if (phase==GRANT) {
    if (terminal_get_info().state==TERMINAL_APPLICATION) phase=RUNNING;
    return false;
  }
  if (phase==RUNNING) {
    el0_context_info_t diagnostic;
    el0_context_get_info(0,&diagnostic);
    if (diagnostic.lifetime==EL0_INSTANCE_TERMINATED) {
      if (diagnostic.completion_reason!=EL0_COMPLETION_APPLICATION_EXIT ||
          diagnostic.exit_status || !diagnostic.address_space_ok) {cancel();return false;}
      if (diagnostic.reclamation!=INSTANCE_RECLAIM_COMPLETE) return false;
      if (el0_context_destroy(processes[0])!=PROCESS_OK) {cancel();return false;}
      phase=SURVIVOR;return false;
    }
    if (!enter(turn)) {cancel();return false;}
    turn=1U-turn;return false;
  }
  if (phase==SURVIVOR) {
    if (el0_context_associated(processes[0]) || !el0_context_live(processes[1]) ||
        !enter(1)) {cancel();return false;}
    if (++continued==8) {
      if (!el0_context_terminate(processes[1])) passed=false;
      phase=CLEANUP;
    }
    return false;
  }
  bool complete=true;
  for (unsigned int n=0;n<2;n++) {
    if (!el0_context_associated(processes[n])) continue;
    el0_context_info_t info;el0_context_get_info(n,&info);
    if (info.lifetime!=EL0_INSTANCE_TERMINATED) {
      el0_context_terminate(processes[n]);complete=false;continue;
    }
    if (info.reclamation!=INSTANCE_RECLAIM_COMPLETE) {complete=false;continue;}
    if (el0_context_destroy(processes[n])!=PROCESS_OK) {passed=false;complete=false;}
  }
  if (!complete || terminal_get_info().state!=TERMINAL_KERNEL) return false;
  page_stats_t after;
  passed=passed && continued==8 && page_get_stats(&after) &&
      !memcmp(&after,&baseline,sizeof(after));
  console_printf("Mixed-image explicit execution/isolation/survival/reclamation: %s\n",
      passed ? "PASS" : "FAIL");
  phase=DONE;return true;
}
