#pragma once
#include <stdbool.h>
#include <stdint.h>

bool system_irq_authority_grant(unsigned int id);
bool system_audit_authority_grant(unsigned int id);
bool system_irq_authority_authorized(unsigned int id);
bool system_audit_authority_authorized(unsigned int id);
// Deferred execution: exact live association, without requiring a claim.
bool system_irq_authority_live(unsigned int id, uint64_t instance);
void system_authority_revoke(unsigned int id, uint64_t instance);
void system_authority_step(void);
