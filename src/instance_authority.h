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
// Observational identity/liveness check; domain checks (claim, mappings,
// operation) are additional requirements. No reconciliation side effects.
bool instance_authority_live(const instance_authority_t *association,
    unsigned int id);
void instance_authority_revoke(instance_authority_t *association,
    unsigned int id, uint64_t instance);
