#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef enum {
  SYSTEM_IRQ_ACTION_NONE, SYSTEM_IRQ_ARM, SYSTEM_IRQ_CLEAR
} system_irq_action_t;
typedef enum {
  SYSTEM_IRQ_NONE,
  SYSTEM_IRQ_PENDING,
  SYSTEM_IRQ_COMPLETED,
  SYSTEM_IRQ_REJECTED,
  SYSTEM_IRQ_FAILED,
  SYSTEM_IRQ_CANCELED,
} system_irq_state_t;
typedef enum {
  SYSTEM_IRQ_REASON_NONE, SYSTEM_IRQ_ENVIRONMENT,
  SYSTEM_IRQ_AUTHORITY, SYSTEM_IRQ_BUSY
} system_irq_reason_t;
typedef struct {
  system_irq_state_t outcome;
  system_irq_action_t action;
  uint64_t serial;
  system_irq_reason_t reason;
} system_irq_outcome_t;
system_irq_outcome_t system_irq_request(unsigned int id, system_irq_action_t action);
system_irq_outcome_t system_irq_request_status(unsigned int id);
// Foreground only, after claim release. One IRQ-specific pending request.
void system_control_step(void);
bool system_control_work_pending(void);
