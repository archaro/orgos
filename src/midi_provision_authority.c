#include "midi_provision_authority.h"
#include "ipc_application.h"
#include "instance_authority.h"

static instance_authority_t owner;

void midi_provision_authority_step(void) {
  instance_authority_reconcile(&owner);
}

bool midi_provision_authority_grant(unsigned int id) {
  return instance_authority_grant(&owner, id);
}

void midi_provision_authority_revoke(unsigned int id, uint64_t instance) {
  instance_authority_revoke(&owner, id, instance);
}

bool midi_provision_authority_authorized(unsigned int id) {
  return instance_authority_live(&owner, id) && ipc_application_eligible(id);
}
