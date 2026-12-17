#include "instance_resources.h"
#include "terminal.h"
#include "usb_policy_authority.h"

void instance_resources_revoke(unsigned int id, uint64_t instance) {
  usb_policy_authority_revoke(id, instance);
  terminal_instance_revoke(id, instance);
}

instance_reclaim_state_t instance_resources_status(unsigned int id,
    uint64_t instance) {
  // USB authority has no asynchronous resource to reclaim. Its policy
  // persists independently. Terminal epoch completion is a real barrier.
  return terminal_instance_reclaimed(id, instance) ?
      INSTANCE_RECLAIM_COMPLETE : INSTANCE_RECLAIM_PENDING;
}

void instance_resources_step(void) {
  terminal_step();
  usb_policy_authority_step();
}
