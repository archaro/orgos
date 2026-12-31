#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "el0_context.h"
#include "terminal.h"
#include "scheduler.h"

typedef enum {
  CONSOLE_SESSION_STARTED, CONSOLE_SESSION_UNAVAILABLE,
  CONSOLE_SESSION_INELIGIBLE, CONSOLE_SESSION_ADMISSION_FAILED,
  CONSOLE_SESSION_POLICY_GRANT_FAILED, CONSOLE_SESSION_GRANT_FAILED,
  CONSOLE_SESSION_OBSERVATION_GRANT_FAILED, CONSOLE_SESSION_CONTROL_GRANT_FAILED,
  CONSOLE_SESSION_MIDI_POLICY_GRANT_FAILED,
  CONSOLE_SESSION_USB_HARDWARE_GRANT_FAILED,
  CONSOLE_SESSION_MIDI_PROVISION_GRANT_FAILED,
  CONSOLE_SESSION_MSI_GRANT_FAILED, CONSOLE_SESSION_SPACE_UNAVAILABLE,
  CONSOLE_SESSION_SPACE_CORRUPT, CONSOLE_SESSION_LAUNCH_FAILED
} console_session_launch_result_t;

typedef enum {
  CONSOLE_PHASE_IDLE,
  CONSOLE_PHASE_START,
  CONSOLE_PHASE_GRANT,
  CONSOLE_PHASE_EXECUTE,
  CONSOLE_PHASE_RECLAIM,
  CONSOLE_PHASE_PACE,
  CONSOLE_PHASE_DEGRADED,
} console_phase_t;
typedef enum {
  CONSOLE_DEGRADED_NONE,
  CONSOLE_DEGRADED_ADMISSION,
  CONSOLE_DEGRADED_REQUIRED_GRANT,
  CONSOLE_DEGRADED_TERMINAL_REQUEST,
  CONSOLE_DEGRADED_HANDOVER_TIMEOUT,
  CONSOLE_DEGRADED_CLEANUP_TIMEOUT,
  CONSOLE_DEGRADED_UNEXPECTED_LIMIT,
  CONSOLE_DEGRADED_SHORT_LOOP,
  CONSOLE_DEGRADED_DESTROY,
  CONSOLE_DEGRADED_EXECUTION,
  CONSOLE_DEGRADED_IDENTITY,
  CONSOLE_DEGRADED_CLOCK,
} console_degraded_t;
typedef enum {
  CONSOLE_OUTCOME_NONE,
  CONSOLE_OUTCOME_COMPLETED,
  CONSOLE_OUTCOME_RESTART,
  CONSOLE_OUTCOME_NONZERO,
  CONSOLE_OUTCOME_FAULT,
  CONSOLE_OUTCOME_WATCHDOG,
  CONSOLE_OUTCOME_TRUSTED,
  CONSOLE_OUTCOME_EXECUTION,
  CONSOLE_OUTCOME_IDENTITY,
  CONSOLE_OUTCOME_BOOTSTRAP,
} console_outcome_t;
typedef uint32_t console_grants_t;
enum {
  CONSOLE_GRANT_USB_POLICY=1U<<0,
  CONSOLE_GRANT_OBSERVATION=1U<<1,
  CONSOLE_GRANT_IRQ_CONTROL=1U<<2,
  CONSOLE_GRANT_AUDIT_CONTROL=1U<<3,
  CONSOLE_GRANT_MIDI_POLICY=1U<<4,
  CONSOLE_GRANT_MSI_CONTROL=1U<<5,
  CONSOLE_GRANT_USB_HARDWARE=1U<<6,
  CONSOLE_GRANT_MIDI_PROVISION=1U<<7,
};

typedef struct {
  bool automatic;
  console_phase_t phase;
  console_degraded_t degraded;
  unsigned int context;
  uint64_t instance;
  console_grants_t required_grants, assigned_grants;
  uint64_t attempts, replacements, terminations, unexpected_total;
  unsigned int unexpected_window;
  uint64_t short_chain, previous_instance;
  console_outcome_t previous_outcome;
  bool previous_exit_valid;
  int32_t previous_exit_status;
  console_session_launch_result_t last_launch;
  uint64_t stage_since, admitted_at, running_at, next_start, now;
  instance_reclaim_state_t reclamation;
  terminal_state_t terminal;
} console_supervisor_status_t;
typedef struct {
  unsigned int context;
  uint64_t instance;
  console_outcome_t outcome;
  el0_termination_t termination;
  el0_completion_reason_t completion;
  bool exit_valid;
  int32_t exit_status;
  uint64_t admitted_at, running_at, ended_at;
  instance_reclaim_state_t reclamation;
  terminal_state_t terminal;
  console_session_launch_result_t launch_result;
  console_grants_t required_grants, assigned_grants;
  bool fault_valid, timeout_valid;
  el0_context_state_t context_state;
  uint64_t kernel_failures;
} console_supervisor_previous_t;

// Once after trusted boot initialization, before any application entry.
// Disabled selections preserve fixed diagnostic execution preconditions.
void console_session_boot(bool automatic);
void console_session_step(void); // Supervision only; never enters EL0.
// Call immediately after normal dispatch, before unrelated foreground work.
void console_session_dispatched(const scheduler_result_t *result);
bool console_session_work_pending(void); // Immediate supervision/notice work.

// Copied observations only. No control, cleanup, reset or admission effects.
void console_session_status(console_supervisor_status_t *status);
bool console_session_previous(console_supervisor_previous_t *previous);
bool console_session_fault(uint64_t instance, el0_context_fault_t *fault);
bool console_session_timeout(uint64_t instance, el0_context_timeout_t *timeout);
