#include "process_limits.h"
#include "execution_watchdog.h"
#include "execution_timer.h"
#include "kernel_status.h"

static execution_watchdog_info_t state;
static execution_watchdog_event_t expired;
static bool pending;

static void maximum(uint64_t *max, uint64_t value) { if (*max < value) *max=value; }
static void count(uint64_t *value) { if (*value != UINT64_MAX) ++*value; }
static bool ticks(uint64_t us, uint64_t *out) {
  if (!us || us > UINT64_MAX/state.frequency) return false;
  uint64_t product=us*state.frequency;
  *out=product/1000000U + (product%1000000U != 0);
  return *out != 0;
}
bool execution_watchdog_init(void) {
  state=(execution_watchdog_info_t){0}; pending=false;
  if (!execution_timer_init()) return false;
  state.frequency=execution_timer_frequency();
  if (!state.frequency || state.frequency>UINT32_MAX) return false;
  state.ready=ticks(APPLICATION_EXECUTION_BUDGET_US,&state.budget_ticks) &&
      ticks(APPLICATION_SCHEDULING_QUANTUM_US,&state.quantum_ticks) &&
      ticks(APPLICATION_FATAL_DIAGNOSTIC_US,&state.fatal_diagnostic_ticks);
  return state.ready;
}
bool execution_watchdog_ready(void) { return state.ready; }
void execution_account_init(execution_account_t *a, execution_policy_t policy) {
  *a=(execution_account_t){.policy=policy,.remaining=policy==EXECUTION_SUPERVISED ?
      state.budget_ticks : policy==EXECUTION_FATAL_DIAGNOSTIC ? state.fatal_diagnostic_ticks : 0};
}
bool execution_watchdog_arm(unsigned int id, uint64_t instance, uint64_t entry,
    execution_account_t *a) {
  if (!state.ready || !a || a->policy>EXECUTION_FATAL_DIAGNOSTIC ||
      id>=PROCESS_CAPACITY || !instance || !entry ||
      execution_timer_irqs_enabled() || state.execution.armed) return false;
  uint64_t began=execution_timer_now();
  execution_timer_stop(); pending=false;
  if (a->policy==EXECUTION_FATAL_DIAGNOSTIC) a->remaining=state.fatal_diagnostic_ticks;
  uint64_t span=a->policy==EXECUTION_FATAL_DIAGNOSTIC ? a->remaining : state.quantum_ticks;
  bool fatal=a->policy!=EXECUTION_ORDINARY;
  if (fatal && a->remaining<span) span=a->remaining;
  uint64_t now=execution_timer_now();
  if (!span || span>UINT64_MAX-now || (fatal && a->remaining>UINT64_MAX-now)) return false;
  state.execution=(execution_watchdog_event_t){.armed=true,.context_id=id,
      .instance=instance,.entry=entry,.started=now,.deadline=now+span,
      .fatal_deadline=fatal ? now+a->remaining : 0,.policy=a->policy};
  execution_timer_start(state.execution.deadline);
  count(&state.arms);
  maximum(&state.max_arm_ticks,execution_timer_now()-began);
  return true;
}
static bool exact(unsigned int id, uint64_t instance, uint64_t entry) {
  return state.execution.context_id==id && state.execution.instance==instance &&
      state.execution.entry==entry;
}
bool execution_watchdog_finish(unsigned int id, uint64_t instance, uint64_t entry,
    execution_watchdog_event_t *event) {
  uint64_t flags=kernel_irq_lock();
  bool accepted=event && exact(id,instance,entry) && state.execution.armed;
  if (accepted) {
    uint64_t now=execution_timer_now();
    *event=state.execution; event->ended_at=now;
    event->reason=event->fatal_deadline && now>=event->fatal_deadline ?
        EXECUTION_FATAL : EXECUTION_RETURN;
    state.execution.armed=false;
    execution_timer_stop(); pending=false;
    if (event->reason==EXECUTION_FATAL) count(&state.timeouts);
    else count(&state.returns);
    maximum(&state.max_return_ticks,now-event->started);
    maximum(&state.max_disarm_ticks,execution_timer_now()-now);
  }
  kernel_irq_unlock(flags);
  return accepted;
}
void execution_watchdog_leave(unsigned int id, uint64_t instance, uint64_t entry) {
  uint64_t flags=kernel_irq_lock();
  if (exact(id,instance,entry)) {
    if (state.execution.armed) {
      state.execution.armed=false;
      execution_timer_stop();
    }
    pending=false;
  }
  kernel_irq_unlock(flags);
}
void execution_watchdog_irq(const exception_frame_t *frame) {
  pending=false;
  execution_watchdog_event_t *e=&state.execution;
  uint64_t now=execution_timer_now();
  bool lower=frame && frame->vector==9U && !(frame->spsr&0x1fU);
  state.last_irq_at=now; state.last_irq_control=execution_timer_control();
  bool due=e->armed && (state.last_irq_control&7U)==5U && now>=e->deadline;
  if (lower && due) {
    expired=*e; expired.irq_at=expired.ended_at=now;
    expired.reason=e->fatal_deadline && now>=e->fatal_deadline ? EXECUTION_FATAL : EXECUTION_QUANTUM;
    e->armed=false; execution_timer_stop();
    if (expired.reason==EXECUTION_FATAL) count(&state.timeouts);
    else count(&state.preemptions);
    pending=true;
  } else {
    count(&state.stale_irqs);
    if (!lower || !e->armed) { e->armed=false; execution_timer_stop(); }
    // Early/stale GIC tokens cannot disable a fresh EL0 comparator.
  }
}
bool execution_watchdog_take(execution_watchdog_event_t *event) {
  if (!event || !pending) return false;
  *event=expired; pending=false; return true;
}
bool execution_account_charge(execution_account_t *a,
    const execution_watchdog_event_t *e, bool qualifying) {
  if (!a || !e || a->policy!=e->policy || e->ended_at<e->started ||
      e->reason>EXECUTION_FATAL || (a->policy==EXECUTION_ORDINARY && e->reason==EXECUTION_FATAL))
    return false;
  uint64_t elapsed=e->ended_at-e->started;
  a->ticks=elapsed>UINT64_MAX-a->ticks ? UINT64_MAX : a->ticks+elapsed;
  if (a->policy!=EXECUTION_ORDINARY)
    a->remaining=elapsed>=a->remaining ? 0 : a->remaining-elapsed;
  if (e->reason==EXECUTION_QUANTUM) count(&a->preemptions);
  if (e->reason==EXECUTION_FATAL) count(&a->timeouts);
  else if (e->reason==EXECUTION_RETURN && qualifying && a->policy==EXECUTION_SUPERVISED)
    a->remaining=state.budget_ticks;
  return true;
}
void execution_watchdog_continued(const execution_watchdog_event_t *e, uint64_t now) {
  if (e && e->reason==EXECUTION_QUANTUM && now>=e->ended_at)
    maximum(&state.max_preemption_return_ticks,now-e->ended_at);
}
void execution_watchdog_read(execution_watchdog_info_t *info) {
  if (!info) return;
  uint64_t flags=kernel_irq_lock(); *info=state; kernel_irq_unlock(flags);
}
