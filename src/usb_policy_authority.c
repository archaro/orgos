#include "usb_policy_authority.h"
#include "ipc_application.h"

static struct {
  unsigned int id;
  uint64_t instance; // Zero denotes no grant; never supplied by EL0.
} owner;

static bool application_info(unsigned int id, el0_context_info_t *info) {
  return el0_context_get_info(id, info) && info->instance &&
      info->workload == EL0_WORKLOAD_APPLICATION && !info->kernel_failures;
}

static bool association_live(void) {
  el0_context_info_t info;
  return owner.instance && application_info(owner.id, &info) &&
      info.instance == owner.instance &&
      (info.state == EL0_CONTEXT_READY || info.state == EL0_CONTEXT_YIELDED ||
       info.state == EL0_CONTEXT_SYSCALL) &&
      el0_context_user_memory_ready(owner.id);
}

void usb_policy_authority_step(void) {
  if (el0_context_foreground_quiescent() && owner.instance &&
      !association_live()) {
    owner.id = 0;
    owner.instance = 0;
  }
}

bool usb_policy_authority_grant(unsigned int id) {
  el0_context_info_t info;
  if (!el0_context_foreground_quiescent() || !application_info(id, &info) ||
      (info.state != EL0_CONTEXT_READY && info.state != EL0_CONTEXT_YIELDED) ||
      !el0_context_user_memory_ready(id))
    return false;
  usb_policy_authority_step();
  if (owner.instance)
    return false;
  owner.id = id;
  owner.instance = info.instance;
  return true;
}

void usb_policy_authority_revoke(unsigned int id, uint64_t instance) {
  if (instance && owner.id == id && owner.instance == instance) {
    owner.id = 0;
    owner.instance = 0;
  }
}

bool usb_policy_authority_authorized(unsigned int id) {
  el0_context_info_t info;
  return owner.instance && owner.id == id && ipc_application_eligible(id) &&
      el0_context_get_info(id, &info) && info.instance == owner.instance;
}
