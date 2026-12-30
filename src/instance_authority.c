#include "instance_authority.h"
#include "el0_context.h"

bool instance_authority_bind(process_ref_t *association,
    process_ref_t reference) {
  unsigned int id = reference.slot;
  if (!el0_context_associated(reference) || !association ||
      association->instance ||
      !el0_context_preparation_ready(reference))
    return false;
  *association = (process_ref_t){id, reference.instance};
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
       !el0_context_owned_live(*association));
}

bool instance_authority_held(const process_ref_t *association,
    process_ref_t reference) {
  return association && reference.instance &&
      association->slot == reference.slot &&
      association->instance == reference.instance &&
      instance_authority_live(association,reference.slot) &&
      el0_context_owned_live(reference);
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
