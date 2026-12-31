#pragma once
#include "el0_context.h"

typedef enum {
  SCHEDULER_IDLE, SCHEDULER_DEFERRED, SCHEDULER_DISPATCHED,
  SCHEDULER_PROCESS_FAILED, SCHEDULER_KERNEL_FAILED
} scheduler_state_t;
typedef struct {
  scheduler_state_t state;
  process_ref_t process;
  uint64_t entry; // Zero if no instruction was entered.
  uint64_t started_at, ended_at; // Execution observation, microseconds.
} scheduler_result_t;

// Sole normal dispatch policy, core-0 foreground only. One bounded rotation,
// at most one syscall_resume(), no recursive servicing or immediate re-entry.
// PROCESS_FAILED has been terminated exactly; KERNEL_FAILED requires a halt.
scheduler_result_t scheduler_step(void);
