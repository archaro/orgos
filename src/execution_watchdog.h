#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "exceptions.h"

// Trusted provisional per-entry policy. No application configuration ABI.
#define APPLICATION_EXECUTION_BUDGET_US 10000U

typedef struct {
  bool armed; // Live state; retained expiry copies describe the prior arming.
  unsigned int context_id;
  uint64_t instance, entry;
  uint64_t started, deadline, irq_at;
} execution_watchdog_event_t;

typedef struct {
  bool ready;
  uint64_t frequency, budget_ticks, arms, returns, timeouts, stale_irqs;
  uint64_t max_return_ticks, max_arm_ticks, max_disarm_ticks;
  uint64_t last_irq_at, last_irq_control;
  execution_watchdog_event_t execution;
} execution_watchdog_info_t;

bool execution_watchdog_init(void);
bool execution_watchdog_ready(void);
// Entry publication/programming with IRQs masked; unique (id,instance,entry).
bool execution_watchdog_arm(unsigned int id, uint64_t instance, uint64_t entry);
void execution_watchdog_leave(unsigned int id, uint64_t instance,
    uint64_t entry);
// IRQ dispatch only: source quiescence precedes GIC EOI. Never edits frames,
// mappings or lifetime, and an early stale IRQ leaves a fresh timer armed.
void execution_watchdog_irq(const exception_frame_t *frame);
// Consume the current IRQ's expiry once, after EOI and integrity validation.
bool execution_watchdog_take(execution_watchdog_event_t *event);
void execution_watchdog_read(execution_watchdog_info_t *info);
