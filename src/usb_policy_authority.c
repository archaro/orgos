#include "usb_policy_authority.h"
#include "ipc_application.h"
#include "instance_authority.h"

static instance_authority_t owner;

void usb_policy_authority_step(void) {
  instance_authority_reconcile(&owner);
}

bool usb_policy_authority_grant(process_ref_t reference) {
  return instance_authority_grant(&owner, reference);
}

void usb_policy_authority_revoke(unsigned int id, uint64_t instance) {
  instance_authority_revoke(&owner, id, instance);
}

bool usb_policy_authority_authorized(unsigned int id) {
  return instance_authority_live(&owner, id) && ipc_application_eligible(id);
}
