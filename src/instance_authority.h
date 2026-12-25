#pragma once

#include <stdbool.h>
#include <stdint.h>

// Trusted association storage, not a user credential or universal privilege.
// Each domain owns its own record and applies its own operation policy.
typedef struct {
  unsigned int context_id;
  uint64_t instance; // Zero means unbound.
} instance_authority_t;

// Bind only an empty record to a quiescent, healthy READY/YIELDED application.
// Reads the boot-unique instance from the context owner, never from EL0.
bool instance_authority_bind(instance_authority_t *association,
    unsigned int id);
// Ordinary single-domain grant: validate the candidate before reconciling
// stale ownership, then bind only if no live owner remains. Domains with
// additional cleanup use bind/reconcile at their own explicit boundary.
bool instance_authority_grant(instance_authority_t *association,
    unsigned int id);
// Foreground-only stale association detection; never changes the record.
// Includes mapping readiness as well as exact instance liveness.
bool instance_authority_stale(const instance_authority_t *association);
// Clear a stale association only at a quiescent foreground boundary.
void instance_authority_reconcile(instance_authority_t *association);
// Observational identity/liveness check; domain checks (claim, mappings,
// operation) are additional requirements. No reconciliation side effects.
bool instance_authority_live(const instance_authority_t *association,
    unsigned int id);
void instance_authority_revoke(instance_authority_t *association,
    unsigned int id, uint64_t instance);
