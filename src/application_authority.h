#pragma once
#include "process_ref.h"
#include <stdbool.h>

// Independent passive domain grants. Identity never implies a grant.
typedef enum {
  APPLICATION_GRANT_OBSERVATION, APPLICATION_GRANT_USB_POLICY,
  APPLICATION_GRANT_MIDI_POLICY, APPLICATION_GRANT_MIDI_PROVISION,
  APPLICATION_GRANT_COUNT
} application_grant_t;
// Validate a healthy exact candidate before reconciling stale ownership.
bool application_authority_grant(application_grant_t grant, process_ref_t process);
void application_authority_revoke(application_grant_t grant,
    unsigned int slot, uint64_t instance);
// Read-only exact APPLICATION claim check; denial has no cleanup effects.
bool application_authority_authorized(application_grant_t grant,unsigned int slot);
// Trusted ownership observation without an APPLICATION syscall claim.
bool application_authority_held(application_grant_t grant,process_ref_t process);
// Quiescent foreground reconciliation; no subsystem work or policy mutation.
void application_authority_step(void);
