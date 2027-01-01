#pragma once

#include "process_ref.h"

#include <stdbool.h>
#include <stdint.h>

// Kernel-private, core-0 foreground USB hardware-request permission.
// Grant requires trusted STAGED/READY/YIELDED preparation. A held association
// remains live while BLOCKED; an existing live association cannot be replaced.
bool usb_hardware_authority_grant(process_ref_t reference);
// Matching cleanup only; stale cleanup cannot revoke a replacement instance.
void usb_hardware_authority_revoke(unsigned int id, uint64_t instance);
// Observational: live instance plus APPLICATION eligibility and owned claim.
// Neither denial nor success reconciles authority or changes hardware.
bool usb_hardware_authority_authorized(unsigned int id);
// Defensive stale cleanup; termination/reset revoke at their boundaries.
// Runs only at quiescent foreground boundaries.
// Cancels matching queued requests; never releases hardware ownership.
void usb_hardware_authority_step(void);

// Foreground execution: exact instance association without an IPC claim.
bool usb_hardware_authority_live(unsigned int id, uint64_t instance);
