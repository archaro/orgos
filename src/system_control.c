#include "system_control.h"
#include "system_authority.h"
#include "el0_context.h"
#include "kernel_status.h"

static struct {
  process_ref_t process;
  system_irq_outcome_t result;
} request;
static uint64_t serial;

system_irq_outcome_t system_irq_request(unsigned int id, system_irq_action_t action) {
  // IPC validates reply capacity before adoption; native admission also
  // rejects invalid actions without publishing or changing the request.
  if (action!=SYSTEM_IRQ_ARM && action!=SYSTEM_IRQ_CLEAR)
    return (system_irq_outcome_t){SYSTEM_IRQ_REJECTED,action,0,SYSTEM_IRQ_ENVIRONMENT};
  if (request.result.outcome == SYSTEM_IRQ_PENDING)
    return (system_irq_outcome_t){SYSTEM_IRQ_REJECTED, action, 0, SYSTEM_IRQ_BUSY};
  el0_context_info_t info;
  if (serial == UINT64_MAX || !el0_context_get_info(id, &info) ||
      !system_irq_authority_authorized(id))
    return (system_irq_outcome_t){SYSTEM_IRQ_FAILED, action, 0, SYSTEM_IRQ_AUTHORITY};
  request.process = (process_ref_t){id, info.instance};
  request.result = (system_irq_outcome_t){SYSTEM_IRQ_PENDING,
      action, ++serial, SYSTEM_IRQ_REASON_NONE};
  return request.result;
}
system_irq_outcome_t system_irq_request_status(unsigned int id) {
  el0_context_info_t info;
  if (!el0_context_get_info(id, &info) || request.process.slot != id ||
      request.process.instance != info.instance)
    return (system_irq_outcome_t){0};
  return request.result;
}
bool system_control_work_pending(void) {
  return request.result.outcome == SYSTEM_IRQ_PENDING;
}
void system_control_step(void) {
  if (request.result.outcome != SYSTEM_IRQ_PENDING ||
      !el0_context_foreground_quiescent()) return;
  // No execution after revocation/replacement, even if the slot number matches.
  if (!el0_context_live(request.process) ||
      !system_irq_authority_live(request.process.slot,
          request.process.instance)) {
    request.result.outcome = SYSTEM_IRQ_CANCELED;
    request.result.reason = SYSTEM_IRQ_AUTHORITY;
    return;
  }
  mmu_info_t info;
  mmu_get_info(&info);
  const mmu_address_space_t *idle = mmu_kernel_address_space();
  if (!idle || info.ttbr0 != idle->root_physical || !mmu_kernel_valid()) {
    request.result.outcome = SYSTEM_IRQ_REJECTED;
    request.result.reason = SYSTEM_IRQ_ENVIRONMENT;
    return;
  }
  // IRQs cannot change grants or start a foreground claim. Each mechanism
  // masks IRQs while clearing/copying its retained observation storage.
  if (request.result.action == SYSTEM_IRQ_ARM) kernel_irq_arm();
  else kernel_irq_clear();
  request.result.outcome = SYSTEM_IRQ_COMPLETED;
}
