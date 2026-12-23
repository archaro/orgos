#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "el0_context.h"
#include "system_abi.h"

typedef enum {
  CONSOLE_SESSION_STARTED, CONSOLE_SESSION_UNAVAILABLE,
  CONSOLE_SESSION_INELIGIBLE, CONSOLE_SESSION_ADMISSION_FAILED,
  CONSOLE_SESSION_POLICY_GRANT_FAILED, CONSOLE_SESSION_GRANT_FAILED,
  CONSOLE_SESSION_OBSERVATION_GRANT_FAILED, CONSOLE_SESSION_CONTROL_GRANT_FAILED,
  CONSOLE_SESSION_MIDI_POLICY_GRANT_FAILED,
  CONSOLE_SESSION_USB_HARDWARE_GRANT_FAILED,
  CONSOLE_SESSION_MIDI_PROVISION_GRANT_FAILED,
  CONSOLE_SESSION_MSI_GRANT_FAILED
} console_session_launch_result_t;

typedef struct {
  uint64_t automatic, recovery, phase, degraded, context, instance;
  uint64_t required_grants, assigned_grants, attempts, replacements;
  uint64_t terminations, unexpected_total, unexpected_window, short_chain;
  uint64_t previous_instance, previous_outcome, previous_exit_valid;
  int32_t previous_exit_status;
  uint64_t last_launch, stage_since, admitted_at, running_at, next_start, now;
  uint64_t reclamation, terminal;
} console_supervisor_status_t;
typedef struct {
  uint64_t context, instance, outcome, termination, completion, exit_valid;
  int32_t exit_status;
  uint64_t admitted_at, running_at, ended_at, reclamation, terminal;
  uint64_t launch_result, required_grants, assigned_grants;
  uint64_t fault_valid, timeout_valid, context_state, kernel_failures;
} console_supervisor_previous_t;

// Once after trusted boot initialization, before any application entry.
// Automatic production policy and explicit development recovery are exclusive.
void console_session_boot(bool automatic, bool recovery);
bool console_session_recovery_allowed(void);
void console_session_step(void); // At most one resume plus applicable syscall.

// Temporary trusted development launch; ordinary admission still grants none.
console_session_launch_result_t console_session_launch(unsigned int id,
    bool usb_policy, bool memory_observation, bool irq_control,
    bool audit_control, bool midi_policy, bool msi_control, bool usb_hardware,
    bool midi_provision);

// Copied observations only. No control, cleanup, reset or admission effects.
void console_session_status(console_supervisor_status_t *status);
bool console_session_previous(console_supervisor_previous_t *previous);
bool console_session_fault(uint64_t instance, el0_context_fault_t *fault);
bool console_session_timeout(uint64_t instance, el0_context_timeout_t *timeout);
