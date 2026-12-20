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
  CONSOLE_SESSION_GRANT_FAILED,
  CONSOLE_SESSION_OBSERVATION_GRANT_FAILED,
  CONSOLE_SESSION_CONTROL_GRANT_FAILED,
  CONSOLE_SESSION_MIDI_POLICY_GRANT_FAILED,
  CONSOLE_SESSION_USB_HARDWARE_GRANT_FAILED,
  CONSOLE_SESSION_MIDI_PROVISION_GRANT_FAILED,
  CONSOLE_SESSION_MSI_GRANT_FAILED
} console_session_launch_result_t;

// Trusted launch only: require KERNEL, quiescence and an EMPTY slot. A
// successful request records the unique instance and awaits a normal grant;
// it does not enter the application or imply that handover has completed.
// USB/MIDI policy, MSI service, observation, IRQ and audit grants are
// explicit and independent of each other and the terminal grant.
// Failed launch revokes only this
// fresh admission's grants; no policy changes or RX handover are performed.
console_session_launch_result_t console_session_launch(unsigned int id,
    bool usb_policy, bool memory_observation, bool irq_control,
    bool audit_control, bool midi_policy, bool msi_control, bool usb_hardware,
    bool midi_provision);

// Call after USB/MIDI service and terminal reconciliation. At most one entry
// plus its syscall service; report once after instance/terminal reclamation.
void console_session_step(void);
