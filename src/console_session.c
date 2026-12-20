#include "console_session.h"
#include "console.h"
#include "terminal.h"
#include "el0_context.h"
#include "syscall.h"
#include "usb_policy_authority.h"
#include "usb_hardware_authority.h"
#include "memory_observation_authority.h"
#include "system_authority.h"
#include "midi_policy_authority.h"
#include "midi_provision_authority.h"
#include "application.identity.h"
#include <stddef.h>

// This is an execution record, not another terminal authority record.
static struct {
  enum { SESSION_IDLE, SESSION_GRANT, SESSION_EXECUTE, SESSION_RECLAIM,
         SESSION_FINISHED } phase;
  unsigned int id;
  uint64_t instance;
  const char *outcome;
  int32_t status;
  bool exited;
} session;

static bool session_context(el0_context_info_t *info) {
  return el0_context_get_info(session.id, info) &&
      info->instance == session.instance &&
      info->workload == EL0_WORKLOAD_APPLICATION;
}

static bool session_owner(terminal_info_t owner) {
  return owner.context_id == session.id && owner.instance == session.instance;
}

static void stop_session(const char *outcome) {
  // Lifetime belongs to the context owner, independently of this consumer.
  el0_context_terminate(session.id, session.instance);
  session.outcome = outcome;
  session.phase = SESSION_RECLAIM;
  // A numeric slot alone never authorizes revoking a replacement owner.
  if (session_owner(terminal_get_info()))
    terminal_revoke();
}

static void observe_completion(void) {
  el0_context_info_t info;
  if (!session_context(&info)) {
    stop_session("instance lost");
  } else if (info.state == EL0_CONTEXT_EXITED &&
      info.completion_reason == EL0_COMPLETION_APPLICATION_EXIT) {
    session.status = info.exit_status;
    session.exited = true;
    // EXIT already revoked permissions and initiated resource reclamation.
    session.outcome = "exited";
    session.phase = SESSION_RECLAIM;
  } else if (info.state == EL0_CONTEXT_FAULTED) {
    session.outcome = "faulted (evidence retained)";
    session.phase = SESSION_RECLAIM;
  } else if (info.kernel_failures) {
    stop_session("execution checks failed");
  } else if (info.termination == EL0_TERMINATION_EXECUTION_TIMEOUT) {
    session.outcome = "execution timeout (evidence retained)";
    session.phase = SESSION_RECLAIM;
  } else if (info.lifetime == EL0_INSTANCE_TERMINATED) {
    session.outcome = "terminated (evidence retained)";
    session.phase = SESSION_RECLAIM;
  }
}

void console_session_step(void) {
  if (session.phase == SESSION_IDLE || session.phase == SESSION_FINISHED)
    return;
  if (session.phase == SESSION_GRANT || session.phase == SESSION_EXECUTE)
    observe_completion();
  terminal_info_t owner = terminal_get_info();
  if (session.phase == SESSION_GRANT || session.phase == SESSION_EXECUTE) {
    if (!session_owner(owner)) {
      stop_session("terminal association lost");
    } else if (owner.state == TERMINAL_APPLICATION) {
      session.phase = SESSION_EXECUTE;
      el0_context_info_t info;
      if (!session_context(&info) ||
          (info.state != EL0_CONTEXT_READY && info.state != EL0_CONTEXT_YIELDED) ||
          !el0_context_foreground_quiescent() ||
          !el0_context_user_memory_ready(session.id) ||
          !syscall_resume(session.id))
        stop_session("execution failed");
      else
        observe_completion();
      // Service has released its claim and restored idle mappings.
      el0_context_reclaim_step();
    } else if (owner.state != TERMINAL_GRANT_PENDING) {
      stop_session("terminal grant failed");
    }
  }
  if (session.phase == SESSION_RECLAIM) {
    // One bounded reconciliation attempt per foreground boundary. A failed
    // mechanism uses normal reclamation, never direct EL1 input enablement.
    // The loop's initial step already handles a previously pending reclaim.
    owner = terminal_get_info();
    el0_context_info_t info;
    bool reclaimed = !session_context(&info) ||
        (info.lifetime == EL0_INSTANCE_TERMINATED &&
         info.reclamation == INSTANCE_RECLAIM_COMPLETE);
    if (owner.state == TERMINAL_KERNEL && reclaimed) {
      console_printf("\nEL0 console %u instance %llu: %s",
          session.id, (unsigned long long)session.instance, session.outcome);
      if (session.exited)
        console_printf(" (status %d)", (int)session.status);
      console_putc('\n');
      session.phase = SESSION_FINISHED; // Report once; retain context evidence.
    }
  }
}

console_session_launch_result_t console_session_launch(unsigned int id,
    bool usb_policy, bool memory_observation, bool irq_control,
    bool audit_control, bool midi_policy, bool msi_control, bool usb_hardware,
    bool midi_provision) {
#if !EMBEDDED_APPLICATION_IS_CONSOLE
  (void)id;
  (void)usb_policy;
  (void)memory_observation;
  (void)irq_control;
  (void)audit_control;
  (void)midi_policy;
  (void)msi_control;
  (void)usb_hardware;
  (void)midi_provision;
  return CONSOLE_SESSION_UNAVAILABLE;
#else
  el0_context_info_t info;
  if ((session.phase != SESSION_IDLE && session.phase != SESSION_FINISHED) ||
      terminal_get_info().state != TERMINAL_KERNEL ||
      !el0_context_foreground_quiescent() ||
      !el0_context_get_info(id, &info) || info.state != EL0_CONTEXT_EMPTY) {
    return CONSOLE_SESSION_INELIGIBLE;
  }
  if (!el0_context_start_application(id)) {
    return CONSOLE_SESSION_ADMISSION_FAILED;
  }
  el0_context_get_info(id, &info);
  uint64_t instance = info.instance;
  if (usb_policy && !usb_policy_authority_grant(id)) {
    if (el0_context_get_info(id, &info) && info.instance == instance)
      el0_context_reset(id);
    return CONSOLE_SESSION_POLICY_GRANT_FAILED;
  }
  if (usb_hardware && !usb_hardware_authority_grant(id)) {
    if (el0_context_get_info(id, &info) && info.instance == instance)
      el0_context_reset(id);
    return CONSOLE_SESSION_USB_HARDWARE_GRANT_FAILED;
  }
  if (midi_provision && !midi_provision_authority_grant(id)) {
    if (el0_context_get_info(id, &info) && info.instance == instance)
      el0_context_reset(id);
    return CONSOLE_SESSION_MIDI_PROVISION_GRANT_FAILED;
  }
  if (midi_policy && !midi_policy_authority_grant(id)) {
    if (el0_context_get_info(id, &info) && info.instance == instance)
      el0_context_reset(id);
    return CONSOLE_SESSION_MIDI_POLICY_GRANT_FAILED;
  }
  if (msi_control && !system_msi_authority_grant(id)) {
    if (el0_context_get_info(id, &info) && info.instance == instance)
      el0_context_reset(id);
    return CONSOLE_SESSION_MSI_GRANT_FAILED;
  }
  if (memory_observation && !memory_observation_authority_grant(id)) {
    if (el0_context_get_info(id, &info) && info.instance == instance)
      el0_context_reset(id); // Revokes this admission's independent grants.
    return CONSOLE_SESSION_OBSERVATION_GRANT_FAILED;
  }
  if ((irq_control && !system_irq_authority_grant(id)) ||
      (audit_control && !system_audit_authority_grant(id))) {
    if (el0_context_get_info(id, &info) && info.instance == instance)
      el0_context_reset(id);
    return CONSOLE_SESSION_CONTROL_GRANT_FAILED;
  }
  if (!terminal_request_grant(id)) {
    midi_provision_authority_revoke(id, instance);
    system_authority_revoke(id, instance);
    usb_policy_authority_revoke(id, instance);
    usb_hardware_authority_revoke(id, instance);
    midi_policy_authority_revoke(id, instance);
    memory_observation_authority_revoke(id, instance);
    // No accepted grant: clean up only this admission, without touching RX.
    if (el0_context_get_info(id, &info) && info.instance == instance)
      el0_context_reset(id);
    return CONSOLE_SESSION_GRANT_FAILED;
  }
  session.id = id;
  session.instance = instance;
  session.outcome = NULL;
  session.status = 0;
  session.exited = false;
  session.phase = SESSION_GRANT;
  return CONSOLE_SESSION_STARTED;
#endif
}
