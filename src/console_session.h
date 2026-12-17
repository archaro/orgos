#pragma once

#include <stdbool.h>

// Kernel-private, core-0 foreground coordination for the embedded console.
// The terminal module remains the sole owner of terminal authority.
typedef enum {
  CONSOLE_SESSION_STARTED,
  CONSOLE_SESSION_UNAVAILABLE,
  CONSOLE_SESSION_INELIGIBLE,
  CONSOLE_SESSION_ADMISSION_FAILED,
  CONSOLE_SESSION_POLICY_GRANT_FAILED,
  CONSOLE_SESSION_GRANT_FAILED
} console_session_launch_result_t;

// Trusted launch only: require KERNEL, quiescence and an EMPTY slot. A
// successful request records the unique instance and awaits a normal grant;
// it does not enter the application or imply that handover has completed.
// USB policy permission is explicit and independent of the terminal grant.
console_session_launch_result_t console_session_launch(unsigned int id,
    bool usb_policy);

// Call after USB/MIDI service and terminal reconciliation. At most one entry
// plus its syscall service; report once after instance/terminal reclamation.
void console_session_step(void);
