#include "system_authority.h"
#include "instance_authority.h"
#include "ipc_application.h"

static instance_authority_t irq_owner, audit_owner, msi_owner;
static void reconcile(instance_authority_t *owner) {
  if (owner->instance && (!instance_authority_live(owner, owner->context_id) ||
      !el0_context_user_memory_ready(owner->context_id)))
    *owner = (instance_authority_t){0};
}
void system_authority_step(void) {
  if (!el0_context_foreground_quiescent()) return;
  reconcile(&irq_owner);
  reconcile(&audit_owner);
  reconcile(&msi_owner);
}
static bool grant(instance_authority_t *owner, unsigned int id) {
  instance_authority_t proposed = {0};
  if (!instance_authority_bind(&proposed, id)) return false;
  system_authority_step();
  if (owner->instance) return false;
  *owner = proposed;
  return true;
}
bool system_irq_authority_grant(unsigned int id) {
  return grant(&irq_owner, id);
}
bool system_audit_authority_grant(unsigned int id) {
  return grant(&audit_owner, id);
}
bool system_msi_authority_grant(unsigned int id) {
  return grant(&msi_owner, id);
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
