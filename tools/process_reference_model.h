#pragma once
#include "process_reference_test.h"

// Context-owner model for service fixtures. Actual lifetime tests link the
// production owner instead; these predicates introduce no fixture identity.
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
