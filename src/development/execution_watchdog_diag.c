#include "development.h"
#include "el0_diag_owner.h"
#include "process_limits.h"
#include "execution_watchdog_diag.h"
#include "execution_watchdog.h"
#include "execution_timer.h"
#include "el0_context.h"
#include "el0_diag_support.h"
#include "application_image.h"
#include "console_output.h"
#include "kernel_status.h"
#include "string.h"
#include "terminal.h"
#include "timer.h"
#include "application_authority.h"
#include "system_authority.h"
#include "el0_arch_diag.h"

extern const char execution_watchdog_spin_loop[];
static unsigned char peer_data[EL0_APP_DATA_BYTES], peer_stack[EL0_STACK_BYTES];
static kernel_irq_record_t irq_evidence[2];

static void report(void) {
  execution_watchdog_info_t info;
  execution_watchdog_read(&info);
  console_printf("Application watchdog: %s, PPI 30, budget %u us\n",
      info.ready ? "configured (delivery requires target test)" : "UNAVAILABLE",
      APPLICATION_FATAL_DIAGNOSTIC_US);
  console_printf("Counter Hz/budget ticks: %llu/%llu\n",
      (unsigned long long)info.frequency,
      (unsigned long long)info.fatal_diagnostic_ticks);
  console_printf("Arms/normal returns/expiry IRQs/stale IRQs: %llu/%llu/%llu/%llu\n",
      (unsigned long long)info.arms, (unsigned long long)info.returns,
      (unsigned long long)info.timeouts, (unsigned long long)info.stale_irqs);
  console_printf("Maximum normal entry/arm/disarm ticks: %llu/%llu/%llu\n",
      (unsigned long long)info.max_return_ticks,
      (unsigned long long)info.max_arm_ticks,
      (unsigned long long)info.max_disarm_ticks);
  console_printf("Last execution: %s, context %u instance %llu entry %llu\n",
      info.execution.armed ? "ARMED" : "DISARMED",
      info.execution.context_id, (unsigned long long)info.execution.instance,
      (unsigned long long)info.execution.entry);
}

static bool delivery_probe(void) {
  // Establish real PPI delivery in EL1 before attempting an infinite EL0
  // workload. This fixed diagnostic has a 100 ms polling failure bound.
  execution_watchdog_info_t before, after;
  execution_watchdog_read(&before);
  uint64_t flags = kernel_irq_lock();
  execution_timer_stop();
  uint64_t deadline = execution_timer_now() + (before.frequency + 999) / 1000;
  execution_timer_start(deadline);
  kernel_irq_unlock(flags);
  uint64_t began = timer_now_us();
  do {
    execution_watchdog_read(&after);
    if (after.stale_irqs != before.stale_irqs)
      break;
  } while (timer_now_us() - began < 100000);
  flags = kernel_irq_lock();
  execution_timer_stop();
  kernel_irq_unlock(flags);
  bool pass = after.stale_irqs == before.stale_irqs + 1 &&
      after.last_irq_at >= deadline && (after.last_irq_control & 7U) == 5U;
  console_printf("EL1 physical-timer delivery: %s (deadline/IRQ ticks %llu/%llu)\n",
      pass ? "PASS" : "FAIL", (unsigned long long)deadline,
      (unsigned long long)after.last_irq_at);
  return pass;
}

void development_watchdog(unsigned int id) {
  if (id >= EL0_CONTEXT_COUNT ||
      !execution_watchdog_ready() || !execution_timer_irqs_enabled() ||
      !el0_context_foreground_quiescent() || !el0_diag_idle_ready() ||
      !el0_diag_contexts_empty() || terminal_get_info().state != TERMINAL_KERNEL) {
    console_puts("Watchdog test refused: requires timer, idle, EMPTY slots and KERNEL terminal.\n");
    return;
  }
  kernel_irq_arm(); // Capture the EL1 probe and subsequent EL0 expiry.
  if (!delivery_probe())
    return;
  unsigned int peer = id ? 0U : 1U;
  bool peer_owned = (el0_context_create_fatal_application(peer,development_application(),
      diagnostic_created(peer)) == PROCESS_OK);
  bool owned = peer_owned &&
      (el0_context_create_watchdog_fixture(id,development_application(),
      diagnostic_created(id)) == PROCESS_OK);
  if (!owned) {
    if (peer_owned)
      diagnostic_retire(peer);
    console_puts("Watchdog test: FAIL (fixture admission)\n");
    return;
  }
  el0_context_info_t before, peer_before, peer_after, after;
  exception_frame_t peer_frame, peer_returned;
  el0_context_get_info(id, &before);
  el0_context_get_info(peer, &peer_before);
  el0_context_get_frame(peer, &peer_frame);
  memcpy(peer_data, el0_context_slot_space(peer)->writable.alias,
      sizeof(peer_data));
  memcpy(peer_stack, el0_context_slot_space(peer)->stack.alias,
      sizeof(peer_stack));
  if (!application_authority_grant(APPLICATION_GRANT_USB_POLICY,diagnostic_reference(id)) ||
      !application_authority_grant(APPLICATION_GRANT_OBSERVATION,diagnostic_reference(id)) ||
      !system_irq_authority_grant(diagnostic_reference(id)) ||
          !system_audit_authority_grant(diagnostic_reference(id)) ||
      !terminal_request_grant(diagnostic_reference(id))) {
    diagnostic_retire(id);
    diagnostic_retire(peer);
    console_puts("Watchdog test: FAIL (grant setup)\n");
    return;
  }
  // The accepted grant retains a real outstanding epoch association. Do not
  // reconcile until after the production reset/replacement gates are tested.
  bool pass = el0_context_launch(diagnostic_reference(id)) == PROCESS_OK &&
      el0_context_resume(diagnostic_reference(id));
  el0_context_timeout_t timeout;
  pass &= el0_context_get_timeout(diagnostic_reference(id), &timeout);
  uint64_t captured_tp=0, peer_tp=1;
  bool tp_pass = el0_arch_kernel_tp_zero() &&
      el0_context_arch_tp(diagnostic_reference(id),&captured_tp) &&
      captured_tp == EL0_ARCH_WATCHDOG_TP &&
      el0_context_arch_tp(diagnostic_reference(peer),&peer_tp) && !peer_tp;
  pass &= tp_pass;
  console_printf("Watchdog thread-pointer capture/kernel/peer isolation: %s\n",
      tp_pass ? "PASS" : "FAIL");
  el0_context_get_info(id, &after);
  el0_context_get_info(peer, &peer_after);
  el0_context_get_frame(peer, &peer_returned);
  pass &= after.state == EL0_CONTEXT_EXITED &&
      after.execution.policy==EXECUTION_FATAL_DIAGNOSTIC &&
      after.execution.preemptions==0 && after.execution.timeouts==1 &&
      after.resumptions==1 && timeout.execution.reason==EXECUTION_FATAL &&
      after.termination == EL0_TERMINATION_EXECUTION_TIMEOUT &&
      after.lifetime == EL0_INSTANCE_TERMINATED &&
      after.reclamation == INSTANCE_RECLAIM_PENDING &&
      after.instance == before.instance && !after.kernel_failures &&
      el0_context_info_switch_valid(&after) &&
      timeout.execution.context_id == id &&
      timeout.execution.instance == before.instance &&
      timeout.execution.entry == after.resumptions &&
      timeout.interrupted.vector == 9U &&
      timeout.interrupted.elr == (uintptr_t)execution_watchdog_spin_loop &&
      timeout.interrupted.sp_el0 == EL0_STACK_TOP &&
      (timeout.interrupted.spsr & 0xf000009fU) == 0x60000000U &&
      timeout.execution.irq_at >= timeout.execution.deadline &&
      timeout.continued_at >= timeout.execution.irq_at;
  for (unsigned int reg = 0; reg < 31; reg++)
    pass &= timeout.interrupted.x[reg] == 0x4100U + reg;
  execution_watchdog_info_t stopped, settled;
  execution_watchdog_read(&stopped);
  timer_delay_us(1000);
  execution_watchdog_read(&settled);
  pass &= !stopped.execution.armed &&
      stopped.last_irq_at == timeout.execution.irq_at &&
      (stopped.last_irq_control & 7U) == 5U &&
      (execution_timer_control() & 3U) == 2U &&
      settled.timeouts == stopped.timeouts &&
      settled.stale_irqs == stopped.stale_irqs;
  pass &= !application_authority_grant(APPLICATION_GRANT_USB_POLICY,diagnostic_reference(id)) &&
      !application_authority_grant(APPLICATION_GRANT_OBSERVATION,diagnostic_reference(id)) &&
      !system_irq_authority_grant(diagnostic_reference(id)) &&
          !system_audit_authority_grant(diagnostic_reference(id)) &&
      !el0_context_resume(diagnostic_reference(id)) &&
      el0_context_destroy(diagnostic_reference(id)) == PROCESS_REJECTED &&
      !(el0_context_create_fatal_application(id,development_application(),
          diagnostic_created(id)) == PROCESS_OK) && (el0_context_slot_space(id) != NULL) &&
      terminal_get_info().state == TERMINAL_RECLAIM_PENDING &&
      el0_diag_same_context(&peer_before, &peer_after) &&
      !memcmp(&peer_frame, &peer_returned, sizeof(peer_frame)) &&
      !memcmp(peer_data, el0_context_slot_space(peer)->writable.alias,
          sizeof(peer_data)) &&
      !memcmp(peer_stack, el0_context_slot_space(peer)->stack.alias,
          sizeof(peer_stack)) &&
      mmu_kernel_valid();
  el0_context_timeout_t retained;
  el0_context_info_t retained_info;
  pass &= el0_context_get_timeout(diagnostic_reference(id), &retained) &&
      el0_context_get_info(id, &retained_info) &&
      !memcmp(&timeout, &retained, sizeof(timeout)) &&
      el0_diag_same_context(&after, &retained_info);
  // Historical proof is captured before timer redirection and remains a
  // value after termination; reading never revisits the original space.
  pass &= kernel_irq_read(irq_evidence) && irq_evidence[0].observed &&
      irq_evidence[0].verified &&
      irq_evidence[0].execution.owner == EXECUTION_OWNER_KERNEL &&
      irq_evidence[1].observed &&
      irq_evidence[1].verified &&
      irq_evidence[1].execution.process.instance == before.instance &&
      irq_evidence[1].execution.process.slot == id &&
      irq_evidence[1].execution.entry == timeout.execution.entry &&
      irq_evidence[1].execution.instruction.valid &&
      timeout.evidence.finalized && timeout.evidence.continuation_valid &&
      timeout.evidence.process.instance == before.instance &&
      timeout.evidence.machine.ttbr0 == after.address_space_root &&
      timeout.evidence.returned_machine.ttbr0 == after.restored_root &&
      irq_evidence[1].execution.machine.ttbr0 == after.address_space_root;
  console_printf("Watchdog involuntary interruption: %s; context %u instance %llu\n",
      pass ? "PASS" : "FAIL", id, (unsigned long long)before.instance);
  if (timeout.execution.instance &&
      timeout.execution.deadline <= timeout.execution.irq_at &&
      timeout.execution.irq_at <= timeout.continued_at)
    console_printf("Budget/IRQ interval/IRQ lateness/IRQ-to-C ticks: %llu/%llu/%llu/%llu\n",
        (unsigned long long)(timeout.execution.deadline - timeout.execution.started),
        (unsigned long long)(timeout.execution.irq_at - timeout.execution.started),
        (unsigned long long)(timeout.execution.irq_at - timeout.execution.deadline),
        (unsigned long long)(timeout.continued_at - timeout.execution.irq_at));
  else
    console_puts("Timeout timing unavailable.\n");
  diagnostic_retire(peer);
  // If entry/setup failed, never leave a live spin fixture waiting for a
  // terminal grant. Cancellation uses the same safe foreground lifetime.
  el0_context_terminate((process_ref_t){id, before.instance});
  // Retain timeout evidence. The outer foreground loop completes the normal
  // receive epoch and editor guard; the operator explicitly resets afterward.
  report();
}
