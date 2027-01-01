#pragma once
#include "console_session.h"
#include "system_control.h"
#include "system_abi.h"

static inline uint64_t ipc_supervisor_phase_code(console_phase_t value) {
  switch (value) {
    case CONSOLE_PHASE_IDLE: return IPC_SYSTEM_SUPERVISOR_PHASE_IDLE;
    case CONSOLE_PHASE_START: return IPC_SYSTEM_SUPERVISOR_PHASE_START;
    case CONSOLE_PHASE_GRANT: return IPC_SYSTEM_SUPERVISOR_PHASE_GRANT;
    case CONSOLE_PHASE_EXECUTE: return IPC_SYSTEM_SUPERVISOR_PHASE_EXECUTE;
    case CONSOLE_PHASE_RECLAIM: return IPC_SYSTEM_SUPERVISOR_PHASE_RECLAIM;
    case CONSOLE_PHASE_PACE: return IPC_SYSTEM_SUPERVISOR_PHASE_PACE;
    case CONSOLE_PHASE_DEGRADED: return IPC_SYSTEM_SUPERVISOR_PHASE_DEGRADED;
  }
  return UINT64_MAX;
}
static inline uint64_t ipc_supervisor_degraded_code(console_degraded_t value) {
  switch (value) {
    case CONSOLE_DEGRADED_NONE: return IPC_SYSTEM_SUPERVISOR_DEGRADED_NONE;
    case CONSOLE_DEGRADED_ADMISSION: return IPC_SYSTEM_SUPERVISOR_DEGRADED_ADMISSION;
    case CONSOLE_DEGRADED_REQUIRED_GRANT: return IPC_SYSTEM_SUPERVISOR_DEGRADED_REQUIRED_GRANT;
    case CONSOLE_DEGRADED_TERMINAL_REQUEST: return IPC_SYSTEM_SUPERVISOR_DEGRADED_TERMINAL_REQUEST;
    case CONSOLE_DEGRADED_HANDOVER_TIMEOUT: return IPC_SYSTEM_SUPERVISOR_DEGRADED_HANDOVER_TIMEOUT;
    case CONSOLE_DEGRADED_CLEANUP_TIMEOUT: return IPC_SYSTEM_SUPERVISOR_DEGRADED_CLEANUP_TIMEOUT;
    case CONSOLE_DEGRADED_UNEXPECTED_LIMIT: return IPC_SYSTEM_SUPERVISOR_DEGRADED_UNEXPECTED_LIMIT;
    case CONSOLE_DEGRADED_SHORT_LOOP: return IPC_SYSTEM_SUPERVISOR_DEGRADED_SHORT_LOOP;
    case CONSOLE_DEGRADED_DESTROY: return IPC_SYSTEM_SUPERVISOR_DEGRADED_DESTROY;
    case CONSOLE_DEGRADED_EXECUTION: return IPC_SYSTEM_SUPERVISOR_DEGRADED_EXECUTION;
    case CONSOLE_DEGRADED_IDENTITY: return IPC_SYSTEM_SUPERVISOR_DEGRADED_IDENTITY;
    case CONSOLE_DEGRADED_CLOCK: return IPC_SYSTEM_SUPERVISOR_DEGRADED_CLOCK;
  }
  return UINT64_MAX;
}
static inline uint64_t ipc_supervisor_outcome_code(console_outcome_t value) {
  switch (value) {
    case CONSOLE_OUTCOME_NONE: return IPC_SYSTEM_SUPERVISOR_OUTCOME_NONE;
    case CONSOLE_OUTCOME_COMPLETED: return IPC_SYSTEM_SUPERVISOR_OUTCOME_COMPLETED;
    case CONSOLE_OUTCOME_RESTART: return IPC_SYSTEM_SUPERVISOR_OUTCOME_RESTART;
    case CONSOLE_OUTCOME_NONZERO: return IPC_SYSTEM_SUPERVISOR_OUTCOME_NONZERO;
    case CONSOLE_OUTCOME_FAULT: return IPC_SYSTEM_SUPERVISOR_OUTCOME_FAULT;
    case CONSOLE_OUTCOME_WATCHDOG: return IPC_SYSTEM_SUPERVISOR_OUTCOME_WATCHDOG;
    case CONSOLE_OUTCOME_TRUSTED: return IPC_SYSTEM_SUPERVISOR_OUTCOME_TRUSTED;
    case CONSOLE_OUTCOME_EXECUTION: return IPC_SYSTEM_SUPERVISOR_OUTCOME_EXECUTION;
    case CONSOLE_OUTCOME_IDENTITY: return IPC_SYSTEM_SUPERVISOR_OUTCOME_IDENTITY;
    case CONSOLE_OUTCOME_BOOTSTRAP: return IPC_SYSTEM_SUPERVISOR_OUTCOME_BOOTSTRAP;
  }
  return UINT64_MAX;
}
static inline uint64_t ipc_supervisor_launch_code(console_session_launch_result_t value) {
  switch (value) {
    case CONSOLE_SESSION_STARTED: return 0;
    case CONSOLE_SESSION_UNAVAILABLE: return 1;
    case CONSOLE_SESSION_INELIGIBLE: return 2;
    case CONSOLE_SESSION_ADMISSION_FAILED: return 3;
    case CONSOLE_SESSION_POLICY_GRANT_FAILED: return 4;
    case CONSOLE_SESSION_GRANT_FAILED: return 5;
    case CONSOLE_SESSION_OBSERVATION_GRANT_FAILED: return 6;
    case CONSOLE_SESSION_CONTROL_GRANT_FAILED: return 7;
    case CONSOLE_SESSION_MIDI_POLICY_GRANT_FAILED: return 8;
    case CONSOLE_SESSION_USB_HARDWARE_GRANT_FAILED: return 9;
    case CONSOLE_SESSION_MIDI_PROVISION_GRANT_FAILED: return 10;
    case CONSOLE_SESSION_MSI_GRANT_FAILED: return 11;
    case CONSOLE_SESSION_SPACE_UNAVAILABLE: return 12;
    case CONSOLE_SESSION_SPACE_CORRUPT: return 13;
    case CONSOLE_SESSION_LAUNCH_FAILED: return 14;
  }
  return UINT64_MAX;
}
static inline uint64_t ipc_supervisor_termination_code(el0_termination_t value) {
  switch (value) {
    case EL0_TERMINATION_NONE: return 0;
    case EL0_TERMINATION_EXIT: return 1;
    case EL0_TERMINATION_FAULT: return 2;
    case EL0_TERMINATION_TRUSTED: return 3;
    case EL0_TERMINATION_EXECUTION_TIMEOUT: return 4;
  }
  return UINT64_MAX;
}
static inline uint64_t ipc_supervisor_completion_code(el0_completion_reason_t value) {
  switch (value) {
    case EL0_COMPLETION_NONE: return 0;
    case EL0_COMPLETION_DIAGNOSTIC: return 1;
    case EL0_COMPLETION_APPLICATION_EXIT: return 2;
  }
  return UINT64_MAX;
}
static inline uint64_t ipc_supervisor_context_code(el0_context_state_t value) {
  switch (value) {
    case EL0_CONTEXT_EMPTY: return 0;
    case EL0_CONTEXT_READY: return 1;
    case EL0_CONTEXT_RUNNING: return 2;
    case EL0_CONTEXT_YIELDED: return 3;
    case EL0_CONTEXT_EXITED: return 4;
    case EL0_CONTEXT_FAULTED: return 5;
    case EL0_CONTEXT_SYSCALL: return 6;
    case EL0_CONTEXT_QUARANTINED: return 7;
    case EL0_CONTEXT_INTERRUPTED: return 8;
    case EL0_CONTEXT_STAGED: return 9;
    case EL0_CONTEXT_BLOCKED: return IPC_SYSTEM_PROCESS_BLOCKED;
  }
  return UINT64_MAX;
}
static inline uint64_t ipc_supervisor_reclaim_code(instance_reclaim_state_t value) {
  switch (value) {
    case INSTANCE_RECLAIM_NONE: return 0;
    case INSTANCE_RECLAIM_COMPLETE: return 1;
    case INSTANCE_RECLAIM_PENDING: return 2;
    case INSTANCE_RECLAIM_BLOCKED: return 3;
  }
  return UINT64_MAX;
}
static inline uint64_t ipc_supervisor_terminal_code(terminal_state_t value) {
  switch (value) {
    case TERMINAL_KERNEL: return 0;
    case TERMINAL_GRANT_PENDING: return 1;
    case TERMINAL_APPLICATION: return 2;
    case TERMINAL_RECLAIM_PENDING: return 3;
  }
  return UINT64_MAX;
}
static inline uint64_t ipc_supervisor_grants_code(console_grants_t grants) {
  uint64_t encoded=0;
  if (grants & CONSOLE_GRANT_USB_POLICY) encoded|=IPC_SYSTEM_CONSOLE_GRANT_USB_POLICY;
  if (grants & CONSOLE_GRANT_OBSERVATION) encoded|=IPC_SYSTEM_CONSOLE_GRANT_OBSERVATION;
  if (grants & CONSOLE_GRANT_IRQ_CONTROL) encoded|=IPC_SYSTEM_CONSOLE_GRANT_IRQ_CONTROL;
  if (grants & CONSOLE_GRANT_AUDIT_CONTROL) encoded|=IPC_SYSTEM_CONSOLE_GRANT_AUDIT_CONTROL;
  if (grants & CONSOLE_GRANT_MIDI_POLICY) encoded|=IPC_SYSTEM_CONSOLE_GRANT_MIDI_POLICY;
  if (grants & CONSOLE_GRANT_MSI_CONTROL) encoded|=IPC_SYSTEM_CONSOLE_GRANT_MSI_CONTROL;
  if (grants & CONSOLE_GRANT_USB_HARDWARE) encoded|=IPC_SYSTEM_CONSOLE_GRANT_USB_HARDWARE;
  if (grants & CONSOLE_GRANT_MIDI_PROVISION) encoded|=IPC_SYSTEM_CONSOLE_GRANT_MIDI_PROVISION;
  return encoded;
}
static inline uint64_t ipc_irq_state_code(system_irq_state_t value) {
  switch (value) {
    case SYSTEM_IRQ_NONE: return IPC_SYSTEM_CONTROL_NONE;
    case SYSTEM_IRQ_PENDING: return IPC_SYSTEM_CONTROL_PENDING;
    case SYSTEM_IRQ_COMPLETED: return IPC_SYSTEM_CONTROL_COMPLETED;
    case SYSTEM_IRQ_REJECTED: return IPC_SYSTEM_CONTROL_REJECTED;
    case SYSTEM_IRQ_FAILED: return IPC_SYSTEM_CONTROL_FAILED;
    case SYSTEM_IRQ_CANCELED: return IPC_SYSTEM_CONTROL_CANCELED;
  }
  return UINT64_MAX;
}
static inline uint64_t ipc_irq_action_code(system_irq_action_t value) {
  switch (value) {
    case SYSTEM_IRQ_ACTION_NONE: return 0;
    case SYSTEM_IRQ_ARM: return IPC_SYSTEM_ARM;
    case SYSTEM_IRQ_CLEAR: return IPC_SYSTEM_CLEAR;
  }
  return UINT64_MAX;
}
static inline uint64_t ipc_irq_reason_code(system_irq_reason_t value) {
  switch (value) {
    case SYSTEM_IRQ_REASON_NONE: return 0;
    case SYSTEM_IRQ_ENVIRONMENT: return 1;
    case SYSTEM_IRQ_AUTHORITY: return 2;
    case SYSTEM_IRQ_BUSY: return 3;
  }
  return UINT64_MAX;
}
