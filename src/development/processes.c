#include "development.h"
#include "el0_diag_owner.h"
#include "development_procedures.h"
#include "execution_watchdog_diag.h"
#include "console_output.h"
#include "syscall.h"
#include "page.h"
#include "timer.h"
#include "string.h"
#include "el0_arch_diag.h"

// Snapshots are fixed-procedure oracles, never a second process owner.
static unsigned char peer_data[EL0_APP_DATA_BYTES], peer_stack[EL0_STACK_BYTES];
static el0_context_fault_t retained;

static bool retire(unsigned int slot) {
  process_ref_t process=diagnostic_reference(slot);
  if (!el0_context_terminate(process)) return false;
  el0_context_reclaim_step();
  if (el0_context_destroy(process)!=PROCESS_OK) return false;
  *diagnostic_created(slot)=(process_ref_t){slot,0};
  return true;
}
static bool run_pair(void) {
  for (unsigned int step=0;step<32;step++) {
    bool live=false;
    for (unsigned int slot=0;slot<2;slot++) {
      el0_context_info_t info;
      if (!el0_context_get_info(slot,&info)) return false;
      if (info.lifetime==EL0_INSTANCE_TERMINATED) continue;
      live=true;
      const user_space_t *peer=el0_context_space(diagnostic_reference(1U-slot));
      if (!peer) return false;
      exception_frame_t before,after;
      el0_context_info_t old,now;
      el0_context_get_frame(1U-slot,&before);
      el0_context_get_info(1U-slot,&old);
      memcpy(peer_data,peer->writable.alias,sizeof(peer_data));
      memcpy(peer_stack,peer->stack.alias,sizeof(peer_stack));
      if (!syscall_resume(diagnostic_reference(slot))) return false;
      el0_context_get_frame(1U-slot,&after);
      el0_context_get_info(1U-slot,&now);
      if (memcmp(&before,&after,sizeof(before)) ||
          memcmp(&old,&now,sizeof(old)) ||
          memcmp(peer_data,peer->writable.alias,sizeof(peer_data)) ||
          memcmp(peer_stack,peer->stack.alias,sizeof(peer_stack))) return false;
    }
    if (!live) return true;
  }
  return false;
}
void development_processes(void) {
  page_stats_t before,after;
  if (!el0_context_empty(0) || !el0_context_empty(1) ||
      !page_get_stats(&before)) {
    console_puts("Generalized processes: REFUSED\n");return;
  }
  bool pass=true;
  uint64_t create_us=0,destroy_us=0,audit_us[2]={0};
  paddr_t previous_root=0,previous_data=0,previous_stack=0;
  process_ref_t stale={0};
  for (unsigned int round=0;pass && round<8;round++) {
    uint64_t began=timer_now_us();
    for (unsigned int n=0;n<8;n++) pass &= mmu_kernel_valid();
    audit_us[0]+=timer_now_us()-began;
    began=timer_now_us();
    for (unsigned int slot=0;slot<2;slot++)
      pass &= el0_context_create_fatal_application(slot,development_application(),diagnostic_created(slot))==PROCESS_OK;
    create_us+=timer_now_us()-began;
    if (!pass) break;
    for (unsigned int slot=0;slot<2;slot++)
      pass &= el0_context_launch(diagnostic_reference(slot))==PROCESS_OK;
    if (!pass) break;
    const user_space_t *a=el0_context_space(diagnostic_reference(0));
    const user_space_t *b=el0_context_space(diagnostic_reference(1));
    pass &= a && b && a->image==b->image && a->space!=b->space &&
        a->writable.alias!=b->writable.alias && a->stack.alias!=b->stack.alias;
    if (!pass) break;
    if (round) pass &= a->space->root_physical==previous_root &&
        a->writable.physical.start==previous_data &&
        a->stack.physical.start==previous_stack && !el0_context_associated(stale) &&
        !el0_context_resume(stale) && el0_context_destroy(stale)==PROCESS_REJECTED;
    previous_root=a->space->root_physical;
    previous_data=a->writable.physical.start;previous_stack=a->stack.physical.start;
    began=timer_now_us();
    for (unsigned int n=0;n<8;n++) pass &= mmu_kernel_valid();
    audit_us[1]+=timer_now_us()-began;
    pass &= run_pair();
    for (unsigned int slot=0;slot<2;slot++) {
      el0_context_info_t info;
      pass &= el0_context_get_info(slot,&info) &&
          info.completion_reason==EL0_COMPLETION_APPLICATION_EXIT &&
          info.exit_status==0 && el0_context_info_switch_valid(&info) && info.stack_mapping.valid;
    }
    if (!pass) break;
    stale=diagnostic_reference(0);
    began=timer_now_us();pass &= retire(0);destroy_us+=timer_now_us()-began;
    pass &= el0_context_create_console_fault_fixture(0,development_application(),diagnostic_created(0))==PROCESS_OK;
    pass &= el0_context_launch(diagnostic_reference(0))==PROCESS_OK;
    if (!pass) break;
    // Owned fault in A must preserve the terminated independent B and return
    // through the same trusted continuation used by ordinary application exit.
    memcpy(peer_data,b->writable.alias,sizeof(peer_data));
    memcpy(peer_stack,b->stack.alias,sizeof(peer_stack));
    pass &= syscall_resume(diagnostic_reference(0)) &&
        el0_context_get_fault(diagnostic_reference(0),&retained) &&
        retained.evidence.captured && retained.evidence.finalized &&
        retained.evidence.continuation_valid &&
        !memcmp(peer_data,b->writable.alias,sizeof(peer_data)) &&
        !memcmp(peer_stack,b->stack.alias,sizeof(peer_stack));
    began=timer_now_us();pass &= retire(0) && retire(1);
    destroy_us+=timer_now_us()-began;
    pass &= page_get_stats(&after) && !memcmp(&before,&after,sizeof(before)) &&
        retained.evidence.root==previous_root &&
        !el0_context_associated(retained.evidence.process);
    console_printf("Process execution/destruction/reuse round %u: %s\n",
        round,pass ? "PASS" : "FAIL");
  }
  console_printf("Process creation/destruction total us: %llu/%llu\n",
      (unsigned long long)create_us,(unsigned long long)destroy_us);
  console_printf("Full MMU audit, 64 calls, empty/two processes us: %llu/%llu\n",
      (unsigned long long)audit_us[0],(unsigned long long)audit_us[1]);
  if (pass) pass = development_arch_contexts();
  console_printf("Generalized processes: %s\n",pass ? "PASS" : "FAIL");
  // Failures retain uncertain processes; never hide an unsafe cleanup barrier.
}
