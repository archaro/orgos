#include "usb_hardware_authority.h"
#include "ipc_application.h"
#include "instance_authority.h"
#include "usb_requests.h"

static instance_authority_t owner;

static bool association_live(void) {
  return instance_authority_live(&owner, owner.context_id) &&
      el0_context_user_memory_ready(owner.context_id);
}

void usb_hardware_authority_step(void) {
  if (el0_context_foreground_quiescent() && owner.instance &&
      !association_live()) {
    usb_requests_revoke(owner.context_id, owner.instance);
    owner = (instance_authority_t){0};
  }
}

bool usb_hardware_authority_grant(unsigned int id) {
  // Validate before stale cleanup, preserving rejected-grant observations.
  instance_authority_t proposed = {0};
  if (!instance_authority_bind(&proposed, id))
    return false;
  usb_hardware_authority_step();
  if (owner.instance)
    return false;
  owner = proposed;
  return true;
}

void usb_hardware_authority_revoke(unsigned int id, uint64_t instance) {
  instance_authority_revoke(&owner, id, instance);
  usb_requests_revoke(id, instance);
}

bool usb_hardware_authority_authorized(unsigned int id) {
  return instance_authority_live(&owner, id) && ipc_application_eligible(id);
}

bool usb_hardware_authority_live(unsigned int id, uint64_t instance) {
  return owner.instance == instance && instance_authority_live(&owner, id) &&
      el0_context_user_memory_ready(id);
}
