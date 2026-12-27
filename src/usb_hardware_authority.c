#include "usb_hardware_authority.h"
#include "el0_context.h"
#include "instance_authority.h"
#include "usb_requests.h"

static process_ref_t owner;

void usb_hardware_authority_step(void) {
  if (instance_authority_stale(&owner)) {
    // Notify the request owner with the original identity before clearing.
    usb_requests_revoke(owner.slot, owner.instance);
    owner = (process_ref_t){0};
  }
}

bool usb_hardware_authority_grant(process_ref_t reference) {
  // Validate before stale cleanup, preserving rejected-grant observations.
  process_ref_t proposed = {0};
  if (!instance_authority_bind(&proposed, reference))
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
  return instance_authority_authorized(&owner, id);
}

bool usb_hardware_authority_live(unsigned int id, uint64_t instance) {
  return owner.instance == instance && instance_authority_live(&owner, id) &&
      el0_context_user_memory_ready(id);
}
