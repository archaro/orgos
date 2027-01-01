#pragma once
#include "process_refs.h"

// Context-owner model for service fixtures. Actual lifetime tests link the
// production owner instead; these predicates introduce no fixture identity.
// READY/SYSCALL fixture records represent already launched owners. STAGED
// preparation is separate and never manufactures an execution or claim.
bool el0_context_empty(unsigned int slot) {
  el0_context_info_t info;
  return slot < EL0_CONTEXT_COUNT && el0_context_get_info(slot, &info) &&
      info.state == EL0_CONTEXT_EMPTY && !info.instance;
}
bool el0_context_reference(unsigned int slot, process_ref_t *reference) {
  if (!reference) return false;
  *reference = (process_ref_t){0};
  process_ref_t value = test_reference(slot);
  if (!value.instance) return false;
  *reference = value;
  return true;
}
bool el0_context_associated(process_ref_t reference) {
  return reference.instance && reference.slot < EL0_CONTEXT_COUNT &&
      test_reference(reference.slot).instance == reference.instance;
}
bool el0_context_live(process_ref_t reference) {
  return el0_context_instance_live(reference.slot, reference.instance);
}
bool el0_context_owned_live(process_ref_t reference) {
  // Service fixtures model mapping health separately from lifetime.
  el0_context_info_t info;
  return el0_context_live(reference) && el0_context_get_info(reference.slot,&info) &&
      !info.space_corrupt && (info.state==EL0_CONTEXT_STAGED ||
       info.state==EL0_CONTEXT_READY || info.state==EL0_CONTEXT_RUNNING ||
       info.state==EL0_CONTEXT_YIELDED || info.state==EL0_CONTEXT_SYSCALL ||
       info.state==EL0_CONTEXT_BLOCKED);
}
bool el0_context_preparation_ready(process_ref_t reference) {
  el0_context_info_t info;
  return el0_context_owned_live(reference) &&
      el0_context_foreground_quiescent() &&
      el0_context_get_info(reference.slot,&info) &&
      info.workload==EL0_WORKLOAD_APPLICATION &&
      (info.state==EL0_CONTEXT_STAGED || info.state==EL0_CONTEXT_READY ||
       info.state==EL0_CONTEXT_YIELDED);
}

// Model only the CPU/context boundary; real owner fixtures use its implementation.
bool el0_context_application_claim(unsigned int id,process_ref_t *reference) {
  if (reference) *reference=(process_ref_t){0};
  el0_context_info_t info;
  if (!el0_context_get_info(id,&info) || info.workload!=EL0_WORKLOAD_APPLICATION ||
      !el0_context_instance_live(id,info.instance) ||
      info.state!=EL0_CONTEXT_SYSCALL || !el0_context_syscall_owned(id)) return false;
  if (reference) *reference=(process_ref_t){id,info.instance};
  return true;
}
