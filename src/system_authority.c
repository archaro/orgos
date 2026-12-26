#include "system_authority.h"
#include "instance_authority.h"
#include "ipc_application.h"

static instance_authority_t irq_owner, audit_owner, msi_owner;
void system_authority_step(void) {
  if (!el0_context_foreground_quiescent()) return;
  instance_authority_reconcile(&irq_owner);
  instance_authority_reconcile(&audit_owner);
  instance_authority_reconcile(&msi_owner);
}
static bool grant(instance_authority_t *owner, process_ref_t reference) {
  instance_authority_t proposed = {0};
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
  return instance_authority_live(&msi_owner, id) && ipc_application_eligible(id);
}
bool system_irq_authority_authorized(unsigned int id) {
  return instance_authority_live(&irq_owner, id) && ipc_application_eligible(id);
}
bool system_audit_authority_authorized(unsigned int id) {
  return instance_authority_live(&audit_owner, id) && ipc_application_eligible(id);
}
bool system_irq_authority_live(unsigned int id, uint64_t instance) {
  return irq_owner.instance == instance && instance_authority_live(&irq_owner, id);
}
void system_authority_revoke(unsigned int id, uint64_t instance) {
  instance_authority_revoke(&irq_owner, id, instance);
  instance_authority_revoke(&audit_owner, id, instance);
  instance_authority_revoke(&msi_owner, id, instance);
}
