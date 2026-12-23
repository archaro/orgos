#include "console_session.h"
#include "console_output.h"
#include "terminal.h"
#include "syscall.h"
#include "usb_policy_authority.h"
#include "usb_hardware_authority.h"
#include "memory_observation_authority.h"
#include "system_authority.h"
#include "midi_policy_authority.h"
#include "midi_provision_authority.h"
#include "application.identity.h"
#include "console_boot_policy.h"
#include "development.h"
#include "console_abi.h"
#include "timer.h"
#include "string.h"
#include "format.h"
#include "uart.h"
#include <stdarg.h>

enum {
  SESSION_IDLE, SESSION_START, SESSION_GRANT, SESSION_EXECUTE,
  SESSION_RECLAIM, SESSION_PACE, SESSION_DEGRADED, SESSION_FINISHED
};
_Static_assert(SESSION_FINISHED == IPC_SYSTEM_SUPERVISOR_PHASE_FINISHED,
    "Supervisor phase encoding");
_Static_assert(CONSOLE_BOOT_GRANTS == 255U, "All eight independent grants");

// This policy consumes lifetime/terminal ownership; it never owns cleanup.
static struct {
  unsigned int phase, id, degraded;
  bool automatic, recovery, started, booted, cancel_pending;
  uint64_t instance, required, assigned, stage_since, admitted, running;
  uint64_t next_start, last_clock, attempts, replacements, terminations;
  uint64_t unexpected_total, short_chain, failures[CONSOLE_FAILURE_LIMIT];
  unsigned int failure_count;
  console_session_launch_result_t launch;
  console_supervisor_previous_t previous;
  el0_context_fault_t fault;
  el0_context_timeout_t timeout;
  char notice[384];
  unsigned int notice_size, notice_sent;
} session;

static void count(uint64_t *n) { if (*n != UINT64_MAX) (*n)++; }
static bool context(el0_context_info_t *info) {
  return session.instance && el0_context_get_info(session.id, info) &&
      info->instance == session.instance &&
      info->workload == EL0_WORKLOAD_APPLICATION;
}
static bool owner(terminal_info_t terminal) {
  return terminal.context_id == session.id &&
      terminal.instance == session.instance && session.instance;
}
static unsigned int window(uint64_t now) {
  unsigned int n = 0;
  for (unsigned int i = 0; i < session.failure_count; i++)
    if (now >= session.failures[i] &&
        now - session.failures[i] <= CONSOLE_FAILURE_WINDOW_US) n++;
  return n;
}
static bool notice_byte(char c, void *unused) {
  (void)unused;
  unsigned int need = c == '\n' ? 2 : 1;
  if (need > sizeof(session.notice) - session.notice_size) return false;
  if (c == '\n') session.notice[session.notice_size++] = '\r';
  session.notice[session.notice_size++] = c;
  return true;
}
static void notice_format(const char *format, ...) {
  va_list args;
  va_start(args, format);
  format_vprintf_checked(notice_byte, NULL, format, args);
  va_end(args);
}
static void notice_step(void) {
  // Retain a single record; a full UART never stalls subsystem progress.
  for (unsigned int n = 0; n < 16 && session.notice_sent < session.notice_size; n++) {
    if (!uart_try_putc((uint8_t)session.notice[session.notice_sent])) return;
    session.notice_sent++;
  }
}
static void degrade(unsigned int reason) {
  static const char *const names[] = {"none", "admission", "required grant",
    "terminal request", "handover timeout", "cleanup timeout",
    "unexpected termination cutoff", "immediate completion loop",
    "reset barrier", "execution check", "instance identity", "clock",
    "boot environment"};
  if (session.phase == SESSION_DEGRADED) return;
  session.degraded = reason;
  session.phase = SESSION_DEGRADED;
  notice_format("Console degraded: %s (%u), context %u instance %llu; "
      "previous outcome %llu status-valid %llu status %d. "
      "Automatic recovery stopped.\n",
      reason < sizeof(names)/sizeof(names[0]) ? names[reason] : "unknown",
      reason, session.id, (unsigned long long)session.instance,
      (unsigned long long)session.previous.outcome,
      (unsigned long long)session.previous.exit_valid,
      (int)session.previous.exit_status);
}
static void cancel_owned(void);
static bool clock_read(uint64_t *now) {
  *now = timer_now_us();
  if (*now < session.last_clock) {
    cancel_owned();
    degrade(IPC_SYSTEM_SUPERVISOR_DEGRADED_CLOCK); return false;
  }
  session.last_clock = *now;
  return true;
}
static bool expired(uint64_t now) {
  return now - session.stage_since >= CONSOLE_RECOVERY_TIMEOUT_US;
}
static void remember(unsigned int outcome, uint64_t now,
    const el0_context_info_t *info) {
  session.previous = (console_supervisor_previous_t){
    .context = session.id, .instance = session.instance, .outcome = outcome,
    .admitted_at = session.admitted, .running_at = session.running,
    .ended_at = now, .launch_result = session.launch,
    .required_grants = session.required, .assigned_grants = session.assigned,
    .terminal = terminal_get_info().state
  };
  session.fault = (el0_context_fault_t){0};
  session.timeout = (el0_context_timeout_t){0};
  if (!info) return;
  session.previous.termination = info->termination;
  session.previous.completion = info->completion_reason;
  session.previous.exit_valid =
      info->completion_reason == EL0_COMPLETION_APPLICATION_EXIT;
  session.previous.exit_status = info->exit_status;
  session.previous.reclamation = info->reclamation;
  session.previous.context_state = info->state;
  session.previous.kernel_failures = info->kernel_failures;
  session.previous.fault_valid = el0_context_get_fault(session.id, &session.fault);
  session.previous.timeout_valid = el0_context_get_timeout(session.id, &session.timeout);
}
// Keep the last executed instance's architectural evidence if replacement
// setup fails. Status separately identifies the failed candidate and grant.
static void remember_bootstrap(uint64_t now, const el0_context_info_t *info) {
  if (!session.previous.outcome ||
      session.previous.outcome == IPC_SYSTEM_SUPERVISOR_OUTCOME_BOOTSTRAP)
    remember(IPC_SYSTEM_SUPERVISOR_OUTCOME_BOOTSTRAP, now, info);
}
static void cancel_owned(void) {
  // Never terminate/reset a replacement identified only by a numeric slot.
  el0_context_info_t info;
  session.cancel_pending = context(&info) &&
      info.lifetime != EL0_INSTANCE_TERMINATED &&
      !el0_context_terminate(session.id, session.instance);
  if (owner(terminal_get_info())) terminal_revoke();
}
static void unexpected(uint64_t now) {
  unsigned int n = 0;
  for (unsigned int i = 0; i < session.failure_count; i++)
    if (now - session.failures[i] <= CONSOLE_FAILURE_WINDOW_US)
      session.failures[n++] = session.failures[i];
  if (n < CONSOLE_FAILURE_LIMIT) session.failures[n++] = now;
  session.failure_count = n;
  count(&session.unexpected_total);
}
static void completed(const el0_context_info_t *info) {
  unsigned int outcome = IPC_SYSTEM_SUPERVISOR_OUTCOME_NONE;
  if (info->termination == EL0_TERMINATION_EXECUTION_TIMEOUT)
    outcome = IPC_SYSTEM_SUPERVISOR_OUTCOME_WATCHDOG;
  else if (info->state == EL0_CONTEXT_FAULTED)
    outcome = IPC_SYSTEM_SUPERVISOR_OUTCOME_FAULT;
  else if (info->completion_reason == EL0_COMPLETION_APPLICATION_EXIT)
    outcome = info->exit_status == CONSOLE_EXIT_RESTART ?
        IPC_SYSTEM_SUPERVISOR_OUTCOME_RESTART : info->exit_status ?
        IPC_SYSTEM_SUPERVISOR_OUTCOME_NONZERO :
        IPC_SYSTEM_SUPERVISOR_OUTCOME_COMPLETED;
  else if (info->lifetime == EL0_INSTANCE_TERMINATED)
    outcome = IPC_SYSTEM_SUPERVISOR_OUTCOME_TRUSTED;
  if (!outcome) return;
  uint64_t now;
  if (!clock_read(&now)) return;
  if (!session.started && session.automatic) {
    cancel_owned();
    remember_bootstrap(now, info);
    degrade(IPC_SYSTEM_SUPERVISOR_DEGRADED_HANDOVER_TIMEOUT);
    return;
  }
  remember(outcome, now, info);
  count(&session.terminations);
  session.phase = SESSION_RECLAIM;
  session.stage_since = now;
  if (!session.automatic) return;
  if (outcome != IPC_SYSTEM_SUPERVISOR_OUTCOME_COMPLETED &&
      outcome != IPC_SYSTEM_SUPERVISOR_OUTCOME_RESTART) unexpected(now);
  if (session.started && now - session.running < CONSOLE_SHORT_RUN_US)
    count(&session.short_chain);
  else session.short_chain = 0;
  // The third event reaches the cutoff; no fourth admission is attempted.
  if (window(now) >= CONSOLE_FAILURE_LIMIT)
    degrade(IPC_SYSTEM_SUPERVISOR_DEGRADED_UNEXPECTED_LIMIT);
  else if (session.short_chain >= CONSOLE_FAILURE_LIMIT)
    degrade(IPC_SYSTEM_SUPERVISOR_DEGRADED_SHORT_LOOP);
}
static void execution_failed(unsigned int outcome, unsigned int reason) {
  uint64_t now = timer_now_us();
  el0_context_info_t info;
  cancel_owned();
  if (!session.started && session.automatic)
    remember_bootstrap(now, context(&info) ? &info : NULL);
  else remember(outcome, now, context(&info) ? &info : NULL);
  if (session.automatic) degrade(reason);
  else { session.phase = SESSION_RECLAIM; session.stage_since = now; }
}

static console_session_launch_result_t admit(unsigned int id, uint64_t required,
    uint64_t *instance, uint64_t *assigned) {
#if !EMBEDDED_APPLICATION_IS_CONSOLE
  (void)id; (void)required; (void)instance; (void)assigned;
  return CONSOLE_SESSION_UNAVAILABLE;
#else
  el0_context_info_t info;
  if (terminal_get_info().state != TERMINAL_KERNEL ||
      !el0_context_foreground_quiescent() ||
      !el0_context_get_info(id, &info) || info.state != EL0_CONTEXT_EMPTY)
    return CONSOLE_SESSION_INELIGIBLE;
  if (!development_console_start(id))
    return CONSOLE_SESSION_ADMISSION_FAILED;
  if (!el0_context_get_info(id, &info) || !info.instance)
    return CONSOLE_SESSION_ADMISSION_FAILED;
  *instance = info.instance;
#define GRANT(bit, function, failure) \
  do { if (required & (bit)) { \
    if (!function(id)) { return (failure); } \
    *assigned |= (bit); \
  } } while (0)
  GRANT(IPC_SYSTEM_CONSOLE_GRANT_USB_POLICY, usb_policy_authority_grant,
      CONSOLE_SESSION_POLICY_GRANT_FAILED);
  GRANT(IPC_SYSTEM_CONSOLE_GRANT_OBSERVATION, memory_observation_authority_grant,
      CONSOLE_SESSION_OBSERVATION_GRANT_FAILED);
  GRANT(IPC_SYSTEM_CONSOLE_GRANT_IRQ_CONTROL, system_irq_authority_grant,
      CONSOLE_SESSION_CONTROL_GRANT_FAILED);
  GRANT(IPC_SYSTEM_CONSOLE_GRANT_AUDIT_CONTROL, system_audit_authority_grant,
      CONSOLE_SESSION_CONTROL_GRANT_FAILED);
  GRANT(IPC_SYSTEM_CONSOLE_GRANT_MIDI_POLICY, midi_policy_authority_grant,
      CONSOLE_SESSION_MIDI_POLICY_GRANT_FAILED);
  GRANT(IPC_SYSTEM_CONSOLE_GRANT_MSI_CONTROL, system_msi_authority_grant,
      CONSOLE_SESSION_MSI_GRANT_FAILED);
  GRANT(IPC_SYSTEM_CONSOLE_GRANT_USB_HARDWARE, usb_hardware_authority_grant,
      CONSOLE_SESSION_USB_HARDWARE_GRANT_FAILED);
  GRANT(IPC_SYSTEM_CONSOLE_GRANT_MIDI_PROVISION, midi_provision_authority_grant,
      CONSOLE_SESSION_MIDI_PROVISION_GRANT_FAILED);
#undef GRANT
  return terminal_request_grant(id) ?
      CONSOLE_SESSION_STARTED : CONSOLE_SESSION_GRANT_FAILED;
#endif
}
void console_session_boot(bool automatic, bool recovery) {
  if (session.booted) return;
  session.booted = true;
  session.automatic = automatic;
  session.recovery = recovery && !automatic;
  session.id = 0;
  session.required = automatic ? CONSOLE_BOOT_GRANTS : 0;
  session.stage_since = session.last_clock = timer_now_us();
  session.phase = automatic ? SESSION_START : SESSION_IDLE;
  if (automatic && recovery) degrade(IPC_SYSTEM_SUPERVISOR_DEGRADED_BOOT_ENVIRONMENT);
}
bool console_session_recovery_allowed(void) { return session.recovery; }

console_session_launch_result_t console_session_launch(unsigned int id,
    bool usb_policy, bool memory_observation, bool irq_control,
    bool audit_control, bool midi_policy, bool msi_control, bool usb_hardware,
    bool midi_provision) {
  if (session.automatic ||
      (session.phase != SESSION_IDLE && session.phase != SESSION_FINISHED))
    return CONSOLE_SESSION_INELIGIBLE;
  uint64_t required = (usb_policy ? IPC_SYSTEM_CONSOLE_GRANT_USB_POLICY : 0) |
      (memory_observation ? IPC_SYSTEM_CONSOLE_GRANT_OBSERVATION : 0) |
      (irq_control ? IPC_SYSTEM_CONSOLE_GRANT_IRQ_CONTROL : 0) |
      (audit_control ? IPC_SYSTEM_CONSOLE_GRANT_AUDIT_CONTROL : 0) |
      (midi_policy ? IPC_SYSTEM_CONSOLE_GRANT_MIDI_POLICY : 0) |
      (msi_control ? IPC_SYSTEM_CONSOLE_GRANT_MSI_CONTROL : 0) |
      (usb_hardware ? IPC_SYSTEM_CONSOLE_GRANT_USB_HARDWARE : 0) |
      (midi_provision ? IPC_SYSTEM_CONSOLE_GRANT_MIDI_PROVISION : 0);
  uint64_t instance = 0, assigned = 0;
  console_session_launch_result_t result = admit(id, required, &instance, &assigned);
  if (result != CONSOLE_SESSION_STARTED) {
    el0_context_info_t info;
    if (instance && el0_context_get_info(id, &info) && info.instance == instance)
      el0_context_reset(id); // Never ran; normal mechanism still gates reset.
    return result;
  }
  session.id = id; session.instance = instance;
  session.required = required; session.assigned = assigned;
  session.admitted = session.stage_since = timer_now_us();
  session.started = false; session.running = 0;
  session.launch = result; session.phase = SESSION_GRANT;
  return result;
}
static void automatic_start(void) {
  uint64_t now;
  if (!clock_read(&now)) return;
  el0_context_info_t info;
  if (!el0_context_foreground_quiescent() ||
      terminal_get_info().state != TERMINAL_KERNEL) {
    if (expired(now)) degrade(IPC_SYSTEM_SUPERVISOR_DEGRADED_HANDOVER_TIMEOUT);
    return;
  }
  if (!el0_context_get_info(0, &info) || info.state != EL0_CONTEXT_EMPTY) {
    degrade(IPC_SYSTEM_SUPERVISOR_DEGRADED_BOOT_ENVIRONMENT); return;
  }
  session.instance = session.assigned = 0;
  session.started = false; session.running = 0;
  session.admitted = session.stage_since = now;
  count(&session.attempts);
  session.launch = admit(0, CONSOLE_BOOT_GRANTS, &session.instance, &session.assigned);
  if (session.launch == CONSOLE_SESSION_STARTED) {
    session.phase = SESSION_GRANT;
    if (session.attempts > 1) count(&session.replacements);
    return;
  }
  cancel_owned();
  remember_bootstrap(now, context(&info) ? &info : NULL);
  unsigned int reason = session.launch == CONSOLE_SESSION_GRANT_FAILED ?
      IPC_SYSTEM_SUPERVISOR_DEGRADED_TERMINAL_REQUEST :
      session.instance ? IPC_SYSTEM_SUPERVISOR_DEGRADED_REQUIRED_GRANT :
      IPC_SYSTEM_SUPERVISOR_DEGRADED_ADMISSION;
  degrade(reason);
}
static void reclaim(void) {
  uint64_t now;
  if (!clock_read(&now)) return;
  el0_context_info_t info;
  if (!context(&info)) {
    if (session.automatic) degrade(IPC_SYSTEM_SUPERVISOR_DEGRADED_IDENTITY);
    else session.phase = SESSION_FINISHED;
    return;
  }
  session.previous.reclamation = info.reclamation;
  session.previous.terminal = terminal_get_info().state;
  if (info.lifetime != EL0_INSTANCE_TERMINATED ||
      info.reclamation != INSTANCE_RECLAIM_COMPLETE ||
      session.previous.terminal != TERMINAL_KERNEL) {
    if (session.automatic && expired(now))
      degrade(IPC_SYSTEM_SUPERVISOR_DEGRADED_CLEANUP_TIMEOUT);
    return;
  }
  if (!session.automatic) {
    console_printf("Console instance %llu completed, status %d; "
        "temporary recovery available.\n", (unsigned long long)session.instance,
        (int)session.previous.exit_status);
    session.phase = SESSION_FINISHED; return;
  }
  // Capture evidence above before normal reset destroys the slot's record.
  if (!el0_context_reset(session.id)) {
    degrade(IPC_SYSTEM_SUPERVISOR_DEGRADED_RESET); return;
  }
  session.instance = 0;
  session.phase = SESSION_PACE;
  session.stage_since = now;
  session.next_start = now > UINT64_MAX-CONSOLE_RESTART_DELAY_US ?
      UINT64_MAX : now+CONSOLE_RESTART_DELAY_US;
}
void console_session_step(void) {
  if (session.phase == SESSION_DEGRADED) {
    notice_step();
    if (session.cancel_pending) cancel_owned();
    return; // No automatic retry or context reuse, even after late cleanup.
  }
  if (session.phase == SESSION_IDLE || session.phase == SESSION_FINISHED) return;
  if (session.phase == SESSION_START) { automatic_start(); return; }
  if (session.phase == SESSION_PACE) {
    uint64_t now;
    if (!clock_read(&now) || now < session.next_start) return;
    session.phase = SESSION_START; session.stage_since = now; return;
  }
  if (session.phase == SESSION_RECLAIM) { reclaim(); return; }
  el0_context_info_t info;
  if (!context(&info)) {
    execution_failed(IPC_SYSTEM_SUPERVISOR_OUTCOME_IDENTITY,
        IPC_SYSTEM_SUPERVISOR_DEGRADED_IDENTITY); return;
  }
  if (info.lifetime == EL0_INSTANCE_TERMINATED || info.state == EL0_CONTEXT_FAULTED) {
    completed(&info); return;
  }
  terminal_info_t terminal = terminal_get_info();
  if (!owner(terminal)) {
    execution_failed(IPC_SYSTEM_SUPERVISOR_OUTCOME_EXECUTION,
        IPC_SYSTEM_SUPERVISOR_DEGRADED_EXECUTION); return;
  }
  if (terminal.state == TERMINAL_GRANT_PENDING) {
    uint64_t now;
    if (!clock_read(&now)) return;
    if (session.automatic && expired(now)) {
      cancel_owned();
      remember_bootstrap(now, context(&info) ? &info : NULL);
      degrade(IPC_SYSTEM_SUPERVISOR_DEGRADED_HANDOVER_TIMEOUT);
    }
    return;
  }
  if (terminal.state != TERMINAL_APPLICATION ||
      (info.state != EL0_CONTEXT_READY && info.state != EL0_CONTEXT_YIELDED) ||
      !el0_context_foreground_quiescent() ||
      !el0_context_user_memory_ready(session.id)) {
    execution_failed(IPC_SYSTEM_SUPERVISOR_OUTCOME_EXECUTION,
        IPC_SYSTEM_SUPERVISOR_DEGRADED_EXECUTION); return;
  }
  if (!session.started) {
    if (!clock_read(&session.running)) return;
    session.started = true;
  }
  session.phase = SESSION_EXECUTE;
  if (!syscall_resume(session.id)) {
    execution_failed(IPC_SYSTEM_SUPERVISOR_OUTCOME_EXECUTION,
        IPC_SYSTEM_SUPERVISOR_DEGRADED_EXECUTION); return;
  }
  if (context(&info)) completed(&info);
  else execution_failed(IPC_SYSTEM_SUPERVISOR_OUTCOME_IDENTITY,
      IPC_SYSTEM_SUPERVISOR_DEGRADED_IDENTITY);
  el0_context_reclaim_step(); // Normal owner progress after the released claim.
}
void console_session_status(console_supervisor_status_t *s) {
  if (!s) return;
  el0_context_info_t info;
  uint64_t now = timer_now_us();
  *s = (console_supervisor_status_t){
    .automatic = session.automatic, .recovery = session.recovery,
    .phase = session.phase, .degraded = session.degraded,
    .context = session.id, .instance = session.instance,
    .required_grants = session.required, .assigned_grants = session.assigned,
    .attempts = session.attempts, .replacements = session.replacements,
    .terminations = session.terminations, .unexpected_total = session.unexpected_total,
    .unexpected_window = window(now), .short_chain = session.short_chain,
    .previous_instance = session.previous.instance,
    .previous_outcome = session.previous.outcome,
    .previous_exit_valid = session.previous.exit_valid,
    .previous_exit_status = session.previous.exit_status,
    .last_launch = session.launch, .stage_since = session.stage_since,
    .admitted_at = session.admitted, .running_at = session.running,
    .next_start = session.next_start, .now = now,
    .reclamation = context(&info) ? info.reclamation : INSTANCE_RECLAIM_NONE,
    .terminal = terminal_get_info().state
  };
}
bool console_session_previous(console_supervisor_previous_t *p) {
  if (!p || !session.previous.outcome) return false;
  *p = session.previous;
  el0_context_info_t info;
  if (session.instance == p->instance && context(&info)) {
    p->reclamation = info.reclamation;
    p->terminal = terminal_get_info().state;
  }
  return true;
}
bool console_session_fault(uint64_t instance, el0_context_fault_t *f) {
  if (!f || instance != session.previous.instance || !session.previous.fault_valid)
    return false;
  *f = session.fault; return true;
}
bool console_session_timeout(uint64_t instance, el0_context_timeout_t *t) {
  if (!t || instance != session.previous.instance || !session.previous.timeout_valid)
    return false;
  *t = session.timeout; return true;
}
