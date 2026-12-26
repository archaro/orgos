#pragma once

#include "process_ref.h"

#include <stdbool.h>
#include <stdint.h>

// Kernel-private, core-0 foreground permission for definition mutation and shared transition dequeue.
// Grant reads trusted instance identity; requires quiescent READY/YIELDED
// APPLICATION admission. An existing live association cannot be replaced.
bool midi_provision_authority_grant(process_ref_t reference);
// Matching cleanup only; stale cleanup cannot revoke a replacement instance.
void midi_provision_authority_revoke(unsigned int id, uint64_t instance);
// Observational: live instance plus APPLICATION eligibility and owned claim.
// Neither denial nor success reconciles authority or changes definitions.
bool midi_provision_authority_authorized(unsigned int id);
// Defensive stale cleanup; termination/reset revoke at their boundaries.
// Runs only at quiescent foreground boundaries.
// Never resets a context, touches terminal input or changes MIDI ownership.
void midi_provision_authority_step(void);
