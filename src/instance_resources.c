#include "instance_resources.h"
#include "terminal.h"
#include "usb_policy_authority.h"
#include "memory_observation_authority.h"
#include "system_authority.h"

void instance_resources_revoke(unsigned int id, uint64_t instance) {
  system_authority_revoke(id, instance);
  usb_policy_authority_revoke(id, instance);
  memory_observation_authority_revoke(id, instance);
  terminal_instance_revoke(id, instance);
}

instance_reclaim_state_t instance_resources_status(unsigned int id,
    uint64_t instance) {
  // Administrative grants have no asynchronous resource to reclaim. USB
  // policy persists independently. Terminal epoch completion is a barrier.
  return terminal_instance_reclaimed(id, instance) ?
      INSTANCE_RECLAIM_COMPLETE : INSTANCE_RECLAIM_PENDING;
}

void instance_resources_step(void) {
  system_authority_step();
  terminal_step();
  usb_policy_authority_step();
  memory_observation_authority_step();
}
