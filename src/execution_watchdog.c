#include "process_limits.h"
#include "execution_watchdog.h"
#include "execution_timer.h"
#include "kernel_status.h"
#include "el0_layout.h"

static execution_watchdog_info_t state;
static execution_watchdog_event_t expired;
static bool pending;

static void maximum(uint64_t *max, uint64_t value) {
  if (*max < value)
    *max = value;
}

bool execution_watchdog_init(void) {
  state = (execution_watchdog_info_t){0};
  pending = false;
  if (!execution_timer_init())
    return false;
  state.frequency = execution_timer_frequency();
  if (!state.frequency || state.frequency > UINT32_MAX)
    return false;
  state.budget_ticks = (state.frequency * APPLICATION_EXECUTION_BUDGET_US +
      999999U) / 1000000U;
  state.ready = state.budget_ticks != 0;
  return state.ready;
}

bool execution_watchdog_ready(void) { return state.ready; }

bool execution_watchdog_arm(unsigned int id, uint64_t instance,
    uint64_t entry) {
  if (!state.ready || id >= EL0_CONTEXT_COUNT || !instance || !entry ||
      execution_timer_irqs_enabled() || state.execution.armed)
    return false;
  uint64_t began = execution_timer_now();
  execution_timer_stop();
  pending = false;
  uint64_t now = execution_timer_now();
  if (UINT64_MAX - now < state.budget_ticks)
    return false;
  state.execution = (execution_watchdog_event_t){true, id, instance, entry,
      now, now + state.budget_ticks, 0};
  execution_timer_start(state.execution.deadline);
  state.arms++;
  maximum(&state.max_arm_ticks, execution_timer_now() - began);
  return true;
}

void execution_watchdog_leave(unsigned int id, uint64_t instance,
    uint64_t entry) {
  uint64_t flags = kernel_irq_lock();
  execution_watchdog_event_t *e = &state.execution;
  if (e->context_id == id && e->instance == instance && e->entry == entry) {
    uint64_t began = execution_timer_now();
    if (e->armed) {
      e->armed = false;
      execution_timer_stop();
      state.returns++;
      maximum(&state.max_return_ticks, began - e->started);
      maximum(&state.max_disarm_ticks, execution_timer_now() - began);
    }
    pending = false;
  }
  kernel_irq_unlock(flags);
}

void execution_watchdog_irq(const exception_frame_t *frame) {
  pending = false;
  execution_watchdog_event_t *e = &state.execution;
  uint64_t now = execution_timer_now();
  bool lower = frame && frame->vector == 9U && !(frame->spsr & 0x1fU);
  state.last_irq_at = now;
  state.last_irq_control = execution_timer_control();
  // A GIC token alone proves no deadline. Require the currently enabled
  // comparator condition AND current entry's counter deadline.
  bool due = e->armed && (state.last_irq_control & 7U) == 5U &&
      now >= e->deadline;
  if (lower && due) {
    expired = *e;
    expired.irq_at = now;
    e->armed = false;
    execution_timer_stop();
    state.timeouts++;
    pending = true;
  } else {
    state.stale_irqs++;
    if (!lower || !e->armed) {
      e->armed = false;
      execution_timer_stop();
    }
    // An early stale token cannot disable a fresh EL0 entry's deadline.
  }
}

bool execution_watchdog_take(execution_watchdog_event_t *event) {
  if (!event || !pending)
    return false;
  *event = expired;
  pending = false;
  return true;
}

void execution_watchdog_read(execution_watchdog_info_t *info) {
  if (!info)
    return;
  uint64_t flags = kernel_irq_lock();
  *info = state;
  kernel_irq_unlock(flags);
}
