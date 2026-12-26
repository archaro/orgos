#include "system_control.h"
#include "system_authority.h"
#include "system_abi.h"
#include "el0_context.h"
#include "kernel_status.h"

static struct {
  process_ref_t process;
  system_irq_outcome_t result;
} request;
static uint64_t serial;

system_irq_outcome_t system_irq_request(unsigned int id, uint32_t action) {
  // IPC validates action, claim, grant, and complete reply capacity first.
  if (request.result.outcome == IPC_SYSTEM_CONTROL_PENDING)
    return (system_irq_outcome_t){IPC_SYSTEM_CONTROL_REJECTED, action, 0, 3};
  el0_context_info_t info;
  if (serial == UINT64_MAX || !el0_context_get_info(id, &info) ||
      !system_irq_authority_authorized(id))
    return (system_irq_outcome_t){IPC_SYSTEM_CONTROL_FAILED, action, 0, 2};
  request.process = (process_ref_t){id, info.instance};
  request.result = (system_irq_outcome_t){IPC_SYSTEM_CONTROL_PENDING,
      action, ++serial, 0};
  return request.result;
}
system_irq_outcome_t system_irq_request_status(unsigned int id) {
  el0_context_info_t info;
  if (!el0_context_get_info(id, &info) || request.process.slot != id ||
      request.process.instance != info.instance)
    return (system_irq_outcome_t){0};
  return request.result;
}
void system_control_step(void) {
  if (request.result.outcome != IPC_SYSTEM_CONTROL_PENDING ||
      !el0_context_foreground_quiescent()) return;
  // No execution after revocation/replacement, even if the slot number matches.
  if (!el0_context_live(request.process) ||
      !system_irq_authority_live(request.process.slot,
          request.process.instance) ||
      !el0_context_user_memory_ready(request.process.slot)) {
    request.result.outcome = IPC_SYSTEM_CONTROL_CANCELED;
    request.result.reason = 2;
    return;
  }
  mmu_info_t info;
  mmu_get_info(&info);
  const mmu_address_space_t *idle = mmu_kernel_address_space();
  if (!idle || info.ttbr0 != idle->root_physical || !mmu_kernel_valid()) {
    request.result.outcome = IPC_SYSTEM_CONTROL_REJECTED;
    request.result.reason = 1;
    return;
  }
  // IRQs cannot change grants or start a foreground claim. Each mechanism
  // masks IRQs while clearing/copying its retained observation storage.
  if (request.result.action == IPC_SYSTEM_ARM) kernel_irq_arm();
  else kernel_irq_clear();
  request.result.outcome = IPC_SYSTEM_CONTROL_COMPLETED;
}
