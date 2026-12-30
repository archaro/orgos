#pragma once

#include "process_ref.h"

#include <stdbool.h>
#include <stdint.h>

// Trusted association storage, not a user credential or universal privilege.
// Each domain owns its own record and applies its own operation policy.

// Bind only an empty record to a quiescent, healthy READY/YIELDED application.
// Validates the supplied exact reference with the context owner before
// reconciliation or mutation; never accepts identity supplied by EL0.
bool instance_authority_bind(process_ref_t *association,
    process_ref_t reference);
// Ordinary single-domain grant: validate the candidate before reconciling
// stale ownership, then bind only if no live owner remains. Domains with
// additional cleanup use bind/reconcile at their own explicit boundary.
bool instance_authority_grant(process_ref_t *association,
    process_ref_t reference);
// Foreground-only stale association detection; never changes the record.
// Includes owned topology integrity, independently of copy/entry readiness.
bool instance_authority_stale(const process_ref_t *association);
// Clear a stale association only at a quiescent foreground boundary.
void instance_authority_reconcile(process_ref_t *association);
// Observational identity/liveness check; domain checks (claim, mappings,
// operation) are additional requirements. No reconciliation side effects.
bool instance_authority_live(const process_ref_t *association,
    unsigned int id);
// Trusted exact ownership query, including STAGED. No claim or mutation.
bool instance_authority_held(const process_ref_t *association,
    process_ref_t reference);
void instance_authority_revoke(process_ref_t *association,
    unsigned int id, uint64_t instance);

// Exact live APPLICATION claim and matching independently granted association.
bool instance_authority_authorized(const process_ref_t *association,
    unsigned int slot);
