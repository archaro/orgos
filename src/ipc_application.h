#pragma once

#include "el0_context.h"

// Observational APPLICATION syscall eligibility, not resource authority.
static inline bool ipc_application_eligible(unsigned int sender) {
  el0_context_info_t info;
  return el0_context_get_info(sender, &info) &&
      info.workload == EL0_WORKLOAD_APPLICATION && info.instance &&
      el0_context_instance_live(sender, info.instance) &&
      info.state == EL0_CONTEXT_SYSCALL && !info.kernel_failures &&
      el0_context_syscall_owned(sender);
}
