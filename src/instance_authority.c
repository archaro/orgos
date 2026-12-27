#include "instance_authority.h"
#include "el0_context.h"

bool instance_authority_bind(process_ref_t *association,
    process_ref_t reference) {
  unsigned int id = reference.slot;
  el0_context_info_t info;
  if (!el0_context_associated(reference) || !association ||
      association->instance ||
      !el0_context_foreground_quiescent() ||
      !el0_context_get_info(id, &info) ||
      !el0_context_live(reference) ||
      info.workload != EL0_WORKLOAD_APPLICATION ||
      (info.state != EL0_CONTEXT_READY && info.state != EL0_CONTEXT_YIELDED) ||
      !el0_context_user_memory_ready(id))
    return false;
  *association = (process_ref_t){id, info.instance};
  return true;
}

bool instance_authority_live(const process_ref_t *association,
    unsigned int id) {
  el0_context_info_t info;
  return association && association->instance &&
      association->slot == id &&
      el0_context_instance_live(id, association->instance) &&
      el0_context_get_info(id, &info) &&
      info.workload == EL0_WORKLOAD_APPLICATION;
}

bool instance_authority_stale(const process_ref_t *association) {
  return association && association->instance &&
      el0_context_foreground_quiescent() &&
      (!instance_authority_live(association, association->slot) ||
       !el0_context_user_memory_ready(association->slot));
}

void instance_authority_reconcile(process_ref_t *association) {
  if (instance_authority_stale(association))
    *association = (process_ref_t){0};
}

bool instance_authority_grant(process_ref_t *association,
    process_ref_t reference) {
  process_ref_t proposed = {0};
  if (!association || !instance_authority_bind(&proposed, reference))
    return false;
  instance_authority_reconcile(association);
  if (association->instance)
    return false;
  *association = proposed;
  return true;
}

void instance_authority_revoke(process_ref_t *association,
    unsigned int id, uint64_t instance) {
  if (association && instance && association->slot == id &&
      association->instance == instance)
    *association = (process_ref_t){0};
}

bool instance_authority_authorized(const process_ref_t *association,
    unsigned int slot) {
  process_ref_t claimed;
  return association && el0_context_application_claim(slot,&claimed) &&
      association->slot==claimed.slot && association->instance==claimed.instance;
}
