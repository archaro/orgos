#include "instance_authority.h"
#include "el0_context.h"

bool instance_authority_bind(instance_authority_t *association,
    unsigned int id) {
  el0_context_info_t info;
  if (!association || association->instance ||
      !el0_context_foreground_quiescent() ||
      !el0_context_get_info(id, &info) ||
      !el0_context_instance_live(id, info.instance) ||
      info.workload != EL0_WORKLOAD_APPLICATION ||
      (info.state != EL0_CONTEXT_READY && info.state != EL0_CONTEXT_YIELDED) ||
      !el0_context_user_memory_ready(id))
    return false;
  *association = (instance_authority_t){id, info.instance};
  return true;
}

bool instance_authority_live(const instance_authority_t *association,
    unsigned int id) {
  el0_context_info_t info;
  return association && association->instance &&
      association->context_id == id &&
      el0_context_instance_live(id, association->instance) &&
      el0_context_get_info(id, &info) &&
      info.workload == EL0_WORKLOAD_APPLICATION;
}

void instance_authority_revoke(instance_authority_t *association,
    unsigned int id, uint64_t instance) {
  if (association && instance && association->context_id == id &&
      association->instance == instance)
    *association = (instance_authority_t){0};
}
