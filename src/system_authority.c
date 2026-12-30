#include "system_authority.h"
#include "instance_authority.h"
#include "el0_context.h"

static process_ref_t irq_owner, audit_owner, msi_owner;
void system_authority_step(void) {
  if (!el0_context_foreground_quiescent()) return;
  instance_authority_reconcile(&irq_owner);
  instance_authority_reconcile(&audit_owner);
  instance_authority_reconcile(&msi_owner);
}
static bool grant(process_ref_t *owner, process_ref_t reference) {
  process_ref_t proposed = {0};
  if (!instance_authority_bind(&proposed, reference)) return false;
  // A valid candidate retains the existing group reconciliation boundary.
  system_authority_step();
  if (owner->instance) return false;
  *owner = proposed;
  return true;
}
bool system_irq_authority_grant(process_ref_t reference) {
  return grant(&irq_owner, reference);
}
bool system_audit_authority_grant(process_ref_t reference) {
  return grant(&audit_owner, reference);
}
bool system_msi_authority_grant(process_ref_t reference) {
  return grant(&msi_owner, reference);
}
bool system_msi_authority_authorized(unsigned int id) {
  return instance_authority_authorized(&msi_owner, id);
}
bool system_irq_authority_authorized(unsigned int id) {
  return instance_authority_authorized(&irq_owner, id);
}
bool system_audit_authority_authorized(unsigned int id) {
  return instance_authority_authorized(&audit_owner, id);
}
bool system_irq_authority_live(unsigned int id, uint64_t instance) {
  return system_irq_authority_held((process_ref_t){id,instance});
}
bool system_irq_authority_held(process_ref_t reference) {
  return instance_authority_held(&irq_owner,reference);
}
bool system_audit_authority_held(process_ref_t reference) {
  return instance_authority_held(&audit_owner,reference);
}
bool system_msi_authority_held(process_ref_t reference) {
  return instance_authority_held(&msi_owner,reference);
}
void system_authority_revoke(unsigned int id, uint64_t instance) {
  instance_authority_revoke(&irq_owner, id, instance);
  instance_authority_revoke(&audit_owner, id, instance);
  instance_authority_revoke(&msi_owner, id, instance);
}
