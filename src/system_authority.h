#pragma once

#include "process_ref.h"
#include <stdbool.h>
#include <stdint.h>

bool system_irq_authority_grant(process_ref_t reference);
bool system_audit_authority_grant(process_ref_t reference);
bool system_irq_authority_authorized(unsigned int id);
bool system_audit_authority_authorized(unsigned int id);
bool system_irq_authority_held(process_ref_t reference);
bool system_audit_authority_held(process_ref_t reference);
bool system_msi_authority_held(process_ref_t reference);
// Deferred execution: exact live association, without requiring a claim.
bool system_irq_authority_live(unsigned int id, uint64_t instance);
void system_authority_revoke(unsigned int id, uint64_t instance);
void system_authority_step(void);

// Independent permission for MSI servicing configuration only.
bool system_msi_authority_grant(process_ref_t reference);
bool system_msi_authority_authorized(unsigned int id);
