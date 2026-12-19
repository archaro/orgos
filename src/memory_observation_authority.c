#include "memory_observation_authority.h"
#include "instance_authority.h"
#include "ipc_application.h"

static instance_authority_t owner;

void memory_observation_authority_step(void) {
  if (el0_context_foreground_quiescent() && owner.instance &&
      (!instance_authority_live(&owner, owner.context_id) ||
       !el0_context_user_memory_ready(owner.context_id)))
    owner = (instance_authority_t){0};
}

bool memory_observation_authority_grant(unsigned int id) {
  instance_authority_t proposed = {0};
  if (!instance_authority_bind(&proposed, id))
    return false;
  memory_observation_authority_step();
  if (owner.instance)
    return false;
  owner = proposed;
  return true;
}

void memory_observation_authority_revoke(unsigned int id, uint64_t instance) {
  instance_authority_revoke(&owner, id, instance);
}

bool memory_observation_authority_authorized(unsigned int id) {
  return instance_authority_live(&owner, id) && ipc_application_eligible(id);
}
