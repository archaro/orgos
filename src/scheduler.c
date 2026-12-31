#include "scheduler.h"
#include "syscall.h"
#include "execution_timer.h"
#include "execution_watchdog.h"
#include "timer.h"

static unsigned int cursor;

static bool idle_root(void) {
  const mmu_address_space_t *idle = mmu_kernel_address_space();
  return mmu_enabled() && idle && mmu_current_root() == idle->root_physical;
}
static scheduler_result_t failed(scheduler_result_t r) {
  // Refusal is a failed execution opportunity, not another runnable retry.
  // Keep the record/evidence and let existing resource owners reclaim it.
  r.state = el0_context_terminate(r.process) ?
      SCHEDULER_PROCESS_FAILED : SCHEDULER_KERNEL_FAILED;
  return r;
}
scheduler_result_t scheduler_step(void) {
  scheduler_result_t r = {.state=SCHEDULER_DEFERRED};
  if (!el0_context_dispatch_quiescent()) return r;
  if (!idle_root()) { r.state=SCHEDULER_KERNEL_FAILED; return r; }
  if (!execution_timer_irqs_enabled() || !execution_watchdog_ready()) return r;
  r.state = SCHEDULER_IDLE;
  for (unsigned int scanned=0; scanned<PROCESS_CAPACITY; scanned++) {
    unsigned int slot = cursor;
    cursor = cursor+1 == PROCESS_CAPACITY ? 0 : cursor+1;
    el0_dispatch_candidate_t candidate = el0_context_dispatch_candidate(slot,&r.process);
    if (candidate == EL0_DISPATCH_SKIP) continue;
    if (candidate == EL0_DISPATCH_INVALID) return failed(r);
    el0_context_info_t before, after;
    if (!el0_context_get_info(slot,&before) || before.instance != r.process.instance) {
      r.state=SCHEDULER_KERNEL_FAILED; return r;
    }
    uint64_t began = timer_now_us();
    bool resumed = syscall_resume(r.process);
    uint64_t ended = timer_now_us();
    if (!el0_context_dispatch_quiescent() || !idle_root() ||
        !el0_context_get_info(slot,&after) || after.instance != r.process.instance ||
        after.resumptions < before.resumptions ||
        after.resumptions-before.resumptions > 1 || ended < began ||
        after.state == EL0_CONTEXT_RUNNING || after.state == EL0_CONTEXT_SYSCALL) {
      r.state=SCHEDULER_KERNEL_FAILED; return r;
    }
    if (after.resumptions != before.resumptions) {
      r.entry=after.resumptions; r.started_at=began; r.ended_at=ended;
    }
    // Diagnose a refusal without charging every normal selection another
    // full audit. Broken trusted mappings are not a process retirement case.
    if (!resumed && !mmu_kernel_valid()) {
      r.state=SCHEDULER_KERNEL_FAILED; return r;
    }
    if (!resumed || after.kernel_failures) return failed(r);
    r.state = r.entry ? SCHEDULER_DISPATCHED : SCHEDULER_KERNEL_FAILED;
    return r;
  }
  r.process=(process_ref_t){0};
  return r;
}
