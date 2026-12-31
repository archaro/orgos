// Actual process/factory/syscall owners; reuse the existing CPU boundary.
#include "process_memory_model.inc"
#include "scheduler.h"
#include "syscall.h"
#include "ipc.h"

bool ipc_call(unsigned int caller,const uint64_t args[6],ipc_result_t *result) {
  (void)caller; (void)args;
  *result=(ipc_result_t){SYSCALL_ENOSYS,0}; return true;
}
static scheduler_result_t step(scheduler_state_t expected) {
  static unsigned int turn;
  uint64_t before=native_entries;
  scheduler_result_t r=scheduler_step();
  turn++;
  if (r.state!=expected)
    fprintf(stderr,"Scheduler turn %u: expected %u got %u, slot %u entry %llu\n",
        turn,expected,r.state,r.process.slot,(unsigned long long)r.entry);
  assert(r.state==expected && native_entries-before<=1);
  if (expected==SCHEDULER_DISPATCHED) assert(native_entries==before+1 && r.entry);
  return r;
}
int main(void) {
  assert(application_catalogue_init()); native_process_setup();
  native_entry_enabled=true;
  step(SCHEDULER_IDLE);
  user_space_ref_t owner;
  user_space_borrow_t borrow;
  assert(user_space_create(test_application(),USER_SPACE_APPLICATION,&owner)==USER_SPACE_OK &&
      user_space_borrow(owner,&borrow));
  step(SCHEDULER_DEFERRED);
  assert(user_space_return(borrow) && user_space_destroy(owner)==USER_SPACE_OK);
  process_ref_t p[PROCESS_CAPACITY];
  for (unsigned int n=0;n<PROCESS_CAPACITY;n++)
    assert(el0_context_create_application(n,test_application(),&p[n])==PROCESS_OK);
  step(SCHEDULER_IDLE); // STAGED is never runnable.
  unsigned int last=PROCESS_CAPACITY-1;
  assert(el0_context_launch(p[last])==PROCESS_OK);
  assert(step(SCHEDULER_DISPATCHED).process.slot==last);
  assert(step(SCHEDULER_DISPATCHED).process.slot==last); // Sparse wraparound.
  native_irq_enabled=false; step(SCHEDULER_DEFERRED); native_irq_enabled=true;
  // A captured synchronous request is excluded, and a claim defers globally.
  assert(el0_context_resume(p[last]));
  step(SCHEDULER_IDLE);
  el0_syscall_request_t call;
  assert(el0_context_syscall_begin(last,&call));
  step(SCHEDULER_DEFERRED);
  assert(el0_context_syscall_complete(last,0,0));
  for (unsigned int n=0;n<last;n++) assert(el0_context_launch(p[n])==PROCESS_OK);
  uint64_t before[PROCESS_CAPACITY];
  for (unsigned int n=0;n<PROCESS_CAPACITY;n++) {
    el0_context_info_t info; assert(el0_context_get_info(n,&info)); before[n]=info.resumptions;
  }
  for (unsigned int turn=0;turn<3*PROCESS_CAPACITY;turn++) {
    scheduler_result_t r=step(SCHEDULER_DISPATCHED);
    assert(r.process.slot==turn%PROCESS_CAPACITY &&
        r.process.instance==p[r.process.slot].instance);
  }
  for (unsigned int n=0;n<PROCESS_CAPACITY;n++) {
    el0_context_info_t info; assert(el0_context_get_info(n,&info));
    assert(info.resumptions==before[n]+3);
  }
  // Remove/reuse the slot under the cursor: no stale identity or inherited
  // eligibility, then the replacement participates in the same rotation.
  process_ref_t old=p[0];
  assert(native_retire(old) &&
      el0_context_create_application(0,test_application(),&p[0])==PROCESS_OK &&
      p[0].instance!=old.instance);
  if (PROCESS_CAPACITY>1) assert(step(SCHEDULER_DISPATCHED).process.slot==1);
  else step(SCHEDULER_IDLE);
  assert(el0_context_launch(p[0])==PROCESS_OK);
  bool replaced=false;
  for (unsigned int n=0;n<PROCESS_CAPACITY;n++) {
    scheduler_result_t r=step(SCHEDULER_DISPATCHED);
    if (!r.process.slot) { assert(r.process.instance==p[0].instance); replaced=true; }
  }
  assert(replaced);
  mmu_space_state_t idle_state=idle.state;
  idle.state=MMU_SPACE_EMPTY;
  step(SCHEDULER_KERNEL_FAILED); // Refusal caused by a trusted registry invariant.
  idle.state=idle_state;
  // A refusal retires that exact candidate and advances; it is not retried.
  native_translation_available=false;
  scheduler_result_t failure=step(SCHEDULER_PROCESS_FAILED);
  assert(!failure.entry && !failure.started_at && !failure.ended_at &&
      !el0_context_live(failure.process));
  native_translation_available=true;
  if (PROCESS_CAPACITY>1) {
    scheduler_result_t next=step(SCHEDULER_DISPATCHED);
    assert(next.process.slot!=failure.process.slot);
  } else step(SCHEDULER_IDLE);
  paddr_t root=current_root; current_root=0x123000;
  step(SCHEDULER_KERNEL_FAILED); current_root=root;
  for (unsigned int n=0;n<PROCESS_CAPACITY;n++) assert(native_retire(p[n]));
  step(SCHEDULER_IDLE);
  puts("Circular/sparse/fair scheduling, claims, reuse and refusal PASS");
}
