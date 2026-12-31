#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "exceptions.h"

// Trusted preparation policy. No application configuration ABI.
#define APPLICATION_SCHEDULING_QUANTUM_US 1000U
#define APPLICATION_EXECUTION_BUDGET_US 10000U
#define APPLICATION_FATAL_DIAGNOSTIC_US 10000U

typedef enum {
  EXECUTION_ORDINARY, EXECUTION_SUPERVISED, EXECUTION_FATAL_DIAGNOSTIC
} execution_policy_t;
typedef enum { EXECUTION_RETURN, EXECUTION_QUANTUM, EXECUTION_FATAL } execution_stop_t;
typedef struct {
  execution_policy_t policy;
  uint64_t ticks, remaining, preemptions, timeouts;
} execution_account_t;

typedef struct {
  bool armed; // Live state; retained expiry copies describe the prior arming.
  unsigned int context_id;
  uint64_t instance, entry;
  uint64_t started, deadline, irq_at;
  uint64_t ended_at, fatal_deadline;
  execution_policy_t policy;
  execution_stop_t reason;
} execution_watchdog_event_t;

typedef struct {
  bool ready;
  uint64_t frequency, budget_ticks, arms, returns, timeouts, stale_irqs;
  uint64_t max_return_ticks, max_arm_ticks, max_disarm_ticks;
  uint64_t last_irq_at, last_irq_control;
  uint64_t quantum_ticks, fatal_diagnostic_ticks, preemptions;
  uint64_t max_preemption_return_ticks;
  execution_watchdog_event_t execution;
} execution_watchdog_info_t;

bool execution_watchdog_init(void);
bool execution_watchdog_ready(void);
// Entry publication/programming with IRQs masked; unique (id,instance,entry).
void execution_account_init(execution_account_t *account, execution_policy_t policy);
bool execution_watchdog_arm(unsigned int id, uint64_t instance, uint64_t entry,
    execution_account_t *account);
// Sample/disarm an exact synchronous return before syscall servicing. A late
// fatal deadline wins over a qualifying trap; irq_at stays zero on this path.
bool execution_watchdog_finish(unsigned int id, uint64_t instance, uint64_t entry,
    execution_watchdog_event_t *event);
// Exact process owner calls once per consumed IRQ/return interval. Qualifying
// SVC #0 traps reset SUPERVISED only while the prior budget is not exhausted.
bool execution_account_charge(execution_account_t *account,
    const execution_watchdog_event_t *event, bool qualifying);
void execution_watchdog_continued(const execution_watchdog_event_t *event,
    uint64_t now);
void execution_watchdog_leave(unsigned int id, uint64_t instance,
    uint64_t entry);
// IRQ dispatch only: source quiescence precedes GIC EOI. Never edits frames,
// mappings or lifetime, and an early stale IRQ leaves a fresh timer armed.
void execution_watchdog_irq(const exception_frame_t *frame);
// Consume the current IRQ's expiry once, after EOI and integrity validation.
bool execution_watchdog_take(execution_watchdog_event_t *event);
void execution_watchdog_read(execution_watchdog_info_t *info);
