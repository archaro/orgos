#pragma once

#include <stdint.h>

typedef enum {
  INSTANCE_RECLAIM_NONE, // Live instance, cleanup has not been requested.
  INSTANCE_RECLAIM_COMPLETE,
  INSTANCE_RECLAIM_PENDING, // Further bounded foreground work can progress.
  INSTANCE_RECLAIM_BLOCKED // Requires external progress/operator resolution.
} instance_reclaim_state_t;

// Explicit subsystem participation, core-0 only. Revoke performs no hardware
// work, input discard, context mutation or cleanup retries. It is safe at an
// owned termination boundary and idempotent for the exact instance.
void instance_resources_revoke(unsigned int id, uint64_t instance);
// Observational barrier, including live owners before trusted reset. Only
// COMPLETE permits reuse; unknown hardware/DMA ownership must never return it.
instance_reclaim_state_t instance_resources_status(unsigned int id,
    uint64_t instance);
// At most one bounded step per participating subsystem, no service claims
// or execution transitions. Context ownership supplies that precondition.
void instance_resources_step(void);

// Future owners retain native records keyed by (id, instance), deny new work
// after revocation, reconcile in step, and report PENDING/BLOCKED until safe.
// Add explicit calls here; no registration, callbacks or resource objects.
// Death is not proof of hardware quiescence. Repeated steps must be safe.
