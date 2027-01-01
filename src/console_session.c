#include "console_session.h"
#include "terminal.h"
#include "application_authority.h"
#include "usb_hardware_authority.h"
#include "system_authority.h"
#include "application.build.h"
#include "console_boot_policy.h"
#include "development.h"
#include "console_abi.h"
#include "timer.h"
#include "string.h"
#include "format.h"
#include "uart.h"
#include <stdarg.h>

_Static_assert(CONSOLE_BOOT_GRANTS == 255U, "All eight independent grants");

// This policy consumes lifetime/terminal ownership; it never owns cleanup.
static struct {
  console_phase_t phase;
  console_degraded_t degraded;
  process_ref_t process;
  bool automatic, started, booted, cancel_pending;
  console_grants_t required, assigned;
  uint64_t stage_since, admitted, running;
  uint64_t next_start, last_clock, attempts, replacements, terminations;
  uint64_t unexpected_total, short_chain, failures[CONSOLE_FAILURE_LIMIT];
  unsigned int failure_count;
  console_session_launch_result_t launch;
  console_supervisor_previous_t previous;
  union {
    el0_context_fault_t fault;
    el0_context_timeout_t timeout;
  } evidence;
  char notice[384];
  unsigned int notice_size, notice_sent;
} session;

static void count(uint64_t *n) { if (*n != UINT64_MAX) (*n)++; }
static bool context(el0_context_info_t *info) {
  return session.process.instance &&
      el0_context_get_info(session.process.slot, info) &&
      info->instance == session.process.instance &&
      info->workload == EL0_WORKLOAD_APPLICATION;
}
static bool owner(terminal_info_t terminal) {
  return terminal.context_id == session.process.slot &&
      terminal.instance == session.process.instance &&
      session.process.instance;
}
static bool required_grants_held(void) {
  process_ref_t p = session.process;
  // assigned is historical evidence only. Query each independent owner now.
  console_grants_t held = 0;
#define HELD(bit, query) do { if (query) held |= (bit); } while (0)
  HELD(CONSOLE_GRANT_USB_POLICY,
      application_authority_held(APPLICATION_GRANT_USB_POLICY,p));
  HELD(CONSOLE_GRANT_OBSERVATION,
      application_authority_held(APPLICATION_GRANT_OBSERVATION,p));
  HELD(CONSOLE_GRANT_IRQ_CONTROL,system_irq_authority_held(p));
  HELD(CONSOLE_GRANT_AUDIT_CONTROL,system_audit_authority_held(p));
  HELD(CONSOLE_GRANT_MIDI_POLICY,
      application_authority_held(APPLICATION_GRANT_MIDI_POLICY,p));
  HELD(CONSOLE_GRANT_MSI_CONTROL,system_msi_authority_held(p));
  HELD(CONSOLE_GRANT_USB_HARDWARE,
      usb_hardware_authority_live(p.slot,p.instance));
  HELD(CONSOLE_GRANT_MIDI_PROVISION,
      application_authority_held(APPLICATION_GRANT_MIDI_PROVISION,p));
#undef HELD
  return (held & session.required) == session.required;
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
static void degrade(console_degraded_t reason) {
  static const char *const names[] = {"none", "admission", "required grant",
    "terminal request", "handover timeout", "cleanup timeout",
    "unexpected termination cutoff", "immediate completion loop",
    "destruction barrier", "execution check", "instance identity", "clock"};
  if (session.phase == CONSOLE_PHASE_DEGRADED) return;
  session.degraded = reason;
  session.phase = CONSOLE_PHASE_DEGRADED;
  notice_format("Console degraded: %s (%u), context %u instance %llu; "
      "launch %u grants %llu/%llu; previous outcome %llu "
      "status-valid %llu status %d. "
      "Automatic recovery stopped.\n",
      reason < sizeof(names)/sizeof(names[0]) ? names[reason] : "unknown",
      reason, session.process.slot,
      (unsigned long long)session.process.instance,
      (unsigned int)session.launch,
      (unsigned long long)session.assigned,
      (unsigned long long)session.required,
      (unsigned long long)session.previous.outcome,
      (unsigned long long)session.previous.exit_valid,
      (int)session.previous.exit_status);
}
static void cancel_owned(void);
static bool clock_observe(uint64_t now) {
  if (now < session.last_clock) {
    cancel_owned();
    degrade(CONSOLE_DEGRADED_CLOCK); return false;
  }
  session.last_clock = now;
  return true;
}
static bool clock_read(uint64_t *now) {
  *now = timer_now_us();
  return clock_observe(*now);
}
static bool expired(uint64_t now) {
  return now - session.stage_since >= CONSOLE_RECOVERY_TIMEOUT_US;
}
static void remember(console_outcome_t outcome, uint64_t now,
    const el0_context_info_t *info) {
  session.previous = (console_supervisor_previous_t){
    .context = session.process.slot, .instance = session.process.instance,
    .outcome = outcome,
    .admitted_at = session.admitted, .running_at = session.running,
    .ended_at = now, .launch_result = session.launch,
    .required_grants = session.required, .assigned_grants = session.assigned,
    .terminal = terminal_get_info().state
  };
  memset(&session.evidence,0,sizeof(session.evidence));
  if (!info) return;
  session.previous.termination = info->termination;
  session.previous.completion = info->completion_reason;
  session.previous.exit_valid =
      info->completion_reason == EL0_COMPLETION_APPLICATION_EXIT;
  session.previous.exit_status = info->exit_status;
  session.previous.reclamation = info->reclamation;
  session.previous.context_state = info->state;
  session.previous.kernel_failures = info->kernel_failures;
  session.previous.fault_valid = el0_context_get_fault(session.process,
      &session.evidence.fault);
  // Getters clear absent outputs. Never let a timeout query erase a fault.
  if (!session.previous.fault_valid)
    session.previous.timeout_valid = el0_context_get_timeout(session.process,
        &session.evidence.timeout);
}
// Keep the last executed instance's architectural evidence if replacement
// setup fails. Status separately identifies the failed candidate and grant.
static void remember_bootstrap(uint64_t now, const el0_context_info_t *info) {
  if (!session.previous.outcome ||
      session.previous.outcome == CONSOLE_OUTCOME_BOOTSTRAP)
    remember(CONSOLE_OUTCOME_BOOTSTRAP, now, info);
}
static void cancel_owned(void) {
  // Never terminate/reset a replacement identified only by a numeric slot.
  el0_context_info_t info;
  session.cancel_pending = context(&info) &&
      info.lifetime != EL0_INSTANCE_TERMINATED &&
      !el0_context_terminate(session.process);
  if (owner(terminal_get_info()))
    terminal_instance_revoke(session.process.slot, session.process.instance);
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
static void completed(const el0_context_info_t *info, uint64_t now) {
  console_outcome_t outcome = CONSOLE_OUTCOME_NONE;
  if (info->termination == EL0_TERMINATION_EXECUTION_TIMEOUT)
    outcome = CONSOLE_OUTCOME_WATCHDOG;
  else if (info->state == EL0_CONTEXT_FAULTED)
    outcome = CONSOLE_OUTCOME_FAULT;
  else if (info->completion_reason == EL0_COMPLETION_APPLICATION_EXIT)
    outcome = info->exit_status == CONSOLE_EXIT_RESTART ?
        CONSOLE_OUTCOME_RESTART : info->exit_status ?
        CONSOLE_OUTCOME_NONZERO :
        CONSOLE_OUTCOME_COMPLETED;
  else if (info->lifetime == EL0_INSTANCE_TERMINATED)
    outcome = CONSOLE_OUTCOME_TRUSTED;
  if (!outcome) return;
  if (!clock_observe(now)) return;
  if (!session.started && session.automatic) {
    cancel_owned();
    remember_bootstrap(now, info);
    degrade(CONSOLE_DEGRADED_HANDOVER_TIMEOUT);
    return;
  }
  remember(outcome, now, info);
  count(&session.terminations);
  session.phase = CONSOLE_PHASE_RECLAIM;
  session.stage_since = now;
  if (outcome != CONSOLE_OUTCOME_COMPLETED &&
      outcome != CONSOLE_OUTCOME_RESTART) unexpected(now);
  if (session.started && now - session.running < CONSOLE_SHORT_RUN_US)
    count(&session.short_chain);
  else session.short_chain = 0;
  // The third event reaches the cutoff; no fourth admission is attempted.
  if (window(now) >= CONSOLE_FAILURE_LIMIT)
    degrade(CONSOLE_DEGRADED_UNEXPECTED_LIMIT);
  else if (session.short_chain >= CONSOLE_FAILURE_LIMIT)
    degrade(CONSOLE_DEGRADED_SHORT_LOOP);
}
static void execution_failed(console_outcome_t outcome, console_degraded_t reason) {
  uint64_t now = timer_now_us();
  el0_context_info_t info;
  cancel_owned();
  if (!session.started && session.automatic)
    remember_bootstrap(now, context(&info) ? &info : NULL);
  else remember(outcome, now, context(&info) ? &info : NULL);
  degrade(reason);
}

static console_session_launch_result_t admit(console_grants_t required,
    process_ref_t *process, console_grants_t *assigned) {
#if !APPLICATION_BOOT_CONSOLE
  (void)required; (void)process; (void)assigned;
  return CONSOLE_SESSION_UNAVAILABLE;
#else
  unsigned int id=0;
  while (id<PROCESS_CAPACITY && !el0_context_empty(id)) id++;
  if (id==PROCESS_CAPACITY || terminal_get_info().state != TERMINAL_KERNEL ||
      !el0_context_foreground_quiescent())
    return CONSOLE_SESSION_INELIGIBLE;
  process_result_t result = development_console_create(id,
      application_catalogue_lookup(APPLICATION_CONSOLE),process);
  if (result != PROCESS_OK)
    return result == PROCESS_UNAVAILABLE ? CONSOLE_SESSION_SPACE_UNAVAILABLE :
        result == PROCESS_CORRUPT ? CONSOLE_SESSION_SPACE_CORRUPT :
        CONSOLE_SESSION_ADMISSION_FAILED;
  if (!el0_context_associated(*process))
    return CONSOLE_SESSION_ADMISSION_FAILED;
  if (!el0_context_set_execution_policy(*process,EXECUTION_SUPERVISED))
    return CONSOLE_SESSION_ADMISSION_FAILED;
#define GRANT(bit, call, failure) \
  do { if (required & (bit)) { \
    if (!(call)) { return (failure); } \
    *assigned |= (bit); \
  } } while (0)
  GRANT(CONSOLE_GRANT_USB_POLICY, application_authority_grant(APPLICATION_GRANT_USB_POLICY,*process),
      CONSOLE_SESSION_POLICY_GRANT_FAILED);
  GRANT(CONSOLE_GRANT_OBSERVATION, application_authority_grant(APPLICATION_GRANT_OBSERVATION,*process),
      CONSOLE_SESSION_OBSERVATION_GRANT_FAILED);
  GRANT(CONSOLE_GRANT_IRQ_CONTROL, system_irq_authority_grant(*process),
      CONSOLE_SESSION_CONTROL_GRANT_FAILED);
  GRANT(CONSOLE_GRANT_AUDIT_CONTROL, system_audit_authority_grant(*process),
      CONSOLE_SESSION_CONTROL_GRANT_FAILED);
  GRANT(CONSOLE_GRANT_MIDI_POLICY, application_authority_grant(APPLICATION_GRANT_MIDI_POLICY,*process),
      CONSOLE_SESSION_MIDI_POLICY_GRANT_FAILED);
  GRANT(CONSOLE_GRANT_MSI_CONTROL, system_msi_authority_grant(*process),
      CONSOLE_SESSION_MSI_GRANT_FAILED);
  GRANT(CONSOLE_GRANT_USB_HARDWARE, usb_hardware_authority_grant(*process),
      CONSOLE_SESSION_USB_HARDWARE_GRANT_FAILED);
  GRANT(CONSOLE_GRANT_MIDI_PROVISION, application_authority_grant(APPLICATION_GRANT_MIDI_PROVISION,*process),
      CONSOLE_SESSION_MIDI_PROVISION_GRANT_FAILED);
#undef GRANT
  return terminal_request_grant(*process) ?
      CONSOLE_SESSION_STARTED : CONSOLE_SESSION_GRANT_FAILED;
#endif
}
void console_session_boot(bool automatic) {
  if (session.booted) return;
  session.booted = true;
  session.automatic = automatic;
  session.required = automatic ? CONSOLE_BOOT_GRANTS : 0;
  session.stage_since = session.last_clock = timer_now_us();
  session.phase = automatic ? CONSOLE_PHASE_START : CONSOLE_PHASE_IDLE;
}
static void automatic_start(void) {
  uint64_t now;
  if (!clock_read(&now)) return;
  el0_context_info_t info;
  if (!el0_context_foreground_quiescent() ||
      terminal_get_info().state != TERMINAL_KERNEL) {
    if (expired(now)) degrade(CONSOLE_DEGRADED_HANDOVER_TIMEOUT);
    return;
  }
  session.process.instance = 0; session.assigned = 0;
  session.started = false; session.running = 0;
  session.admitted = session.stage_since = now;
  count(&session.attempts);
  session.launch = admit(CONSOLE_BOOT_GRANTS, &session.process,
      &session.assigned);
  if (session.launch == CONSOLE_SESSION_STARTED) {
    session.phase = CONSOLE_PHASE_GRANT;
    if (session.attempts > 1) count(&session.replacements);
    return;
  }
  cancel_owned();
  remember_bootstrap(now, context(&info) ? &info : NULL);
  console_degraded_t reason = session.launch == CONSOLE_SESSION_GRANT_FAILED ?
      CONSOLE_DEGRADED_TERMINAL_REQUEST :
      session.process.instance ?
          CONSOLE_DEGRADED_REQUIRED_GRANT :
          CONSOLE_DEGRADED_ADMISSION;
  degrade(reason);
}
static void reclaim(void) {
  uint64_t now;
  if (!clock_read(&now)) return;
  el0_context_info_t info;
  if (!context(&info)) {
    degrade(CONSOLE_DEGRADED_IDENTITY);
    return;
  }
  session.previous.reclamation = info.reclamation;
  session.previous.terminal = terminal_get_info().state;
  if (info.lifetime != EL0_INSTANCE_TERMINATED ||
      info.reclamation != INSTANCE_RECLAIM_COMPLETE ||
      session.previous.terminal != TERMINAL_KERNEL) {
    if (session.automatic && expired(now))
      degrade(CONSOLE_DEGRADED_CLEANUP_TIMEOUT);
    return;
  }
  // Capture evidence above before destruction releases the slot's record.
  if (el0_context_destroy(session.process) != PROCESS_OK) {
    degrade(CONSOLE_DEGRADED_DESTROY); return;
  }
  session.process.instance = 0;
  session.phase = CONSOLE_PHASE_PACE;
  session.stage_since = now;
  session.next_start = now > UINT64_MAX-CONSOLE_RESTART_DELAY_US ?
      UINT64_MAX : now+CONSOLE_RESTART_DELAY_US;
}
void console_session_step(void) {
  if (session.phase == CONSOLE_PHASE_DEGRADED) {
    notice_step();
    if (session.cancel_pending) cancel_owned();
    return; // No automatic retry or context reuse, even after late cleanup.
  }
  if (session.phase == CONSOLE_PHASE_IDLE) return;
  if (session.phase == CONSOLE_PHASE_START) { automatic_start(); return; }
  if (session.phase == CONSOLE_PHASE_PACE) {
    uint64_t now;
    if (!clock_read(&now) || now < session.next_start) return;
    session.phase = CONSOLE_PHASE_START; session.stage_since = now; return;
  }
  if (session.phase == CONSOLE_PHASE_RECLAIM) { reclaim(); return; }
  el0_context_info_t info;
  if (!context(&info)) {
    execution_failed(CONSOLE_OUTCOME_IDENTITY,
        CONSOLE_DEGRADED_IDENTITY); return;
  }
  if (info.lifetime == EL0_INSTANCE_TERMINATED || info.state == EL0_CONTEXT_FAULTED) {
    completed(&info,timer_now_us()); return;
  }
  terminal_info_t terminal = terminal_get_info();
  if (!owner(terminal)) {
    execution_failed(CONSOLE_OUTCOME_EXECUTION,
        CONSOLE_DEGRADED_EXECUTION); return;
  }
  if (session.phase == CONSOLE_PHASE_GRANT) {
    uint64_t now;
    if (!clock_read(&now)) return;
    if (session.automatic && expired(now)) {
      cancel_owned();
      remember_bootstrap(now, context(&info) ? &info : NULL);
      degrade(CONSOLE_DEGRADED_HANDOVER_TIMEOUT); return;
    }
    if (info.state != EL0_CONTEXT_STAGED || !required_grants_held()) {
      execution_failed(CONSOLE_OUTCOME_BOOTSTRAP,
          CONSOLE_DEGRADED_REQUIRED_GRANT); return;
    }
  }
  if (terminal.state == TERMINAL_GRANT_PENDING) {
    uint64_t now;
    if (!clock_read(&now)) return;
    if (session.automatic && expired(now)) {
      cancel_owned();
      remember_bootstrap(now, context(&info) ? &info : NULL);
      degrade(CONSOLE_DEGRADED_HANDOVER_TIMEOUT);
    }
    return;
  }
  if (terminal.state == TERMINAL_APPLICATION &&
      session.phase == CONSOLE_PHASE_GRANT) {
    if (el0_context_launch(session.process) != PROCESS_OK) {
      session.launch = CONSOLE_SESSION_LAUNCH_FAILED;
      execution_failed(CONSOLE_OUTCOME_BOOTSTRAP,
          CONSOLE_DEGRADED_EXECUTION); return;
    }
    if (!context(&info)) {
      execution_failed(CONSOLE_OUTCOME_IDENTITY,
          CONSOLE_DEGRADED_IDENTITY); return;
    }
    // Launch is a one-time transition. READY may wait for selection for any
    // number of foreground passes without repeating grants or launch.
    session.phase = CONSOLE_PHASE_EXECUTE;
  }
  if (terminal.state != TERMINAL_APPLICATION ||
      (info.state != EL0_CONTEXT_READY && info.state != EL0_CONTEXT_YIELDED &&
       info.state != EL0_CONTEXT_BLOCKED)) {
    execution_failed(CONSOLE_OUTCOME_EXECUTION,
        CONSOLE_DEGRADED_EXECUTION); return;
  }
}
void console_session_dispatched(const scheduler_result_t *r) {
  if (!r || session.phase != CONSOLE_PHASE_EXECUTE ||
      r->process.slot != session.process.slot ||
      r->process.instance != session.process.instance) return;
  el0_context_info_t info;
  if (!context(&info)) {
    execution_failed(CONSOLE_OUTCOME_IDENTITY,CONSOLE_DEGRADED_IDENTITY); return;
  }
  if (r->entry && !session.started) {
    if (r->entry != 1 || !clock_observe(r->started_at)) {
      execution_failed(CONSOLE_OUTCOME_EXECUTION,CONSOLE_DEGRADED_EXECUTION); return;
    }
    session.running=r->started_at; session.started=true;
  }
  if (r->state == SCHEDULER_PROCESS_FAILED) {
    execution_failed(CONSOLE_OUTCOME_EXECUTION,
        CONSOLE_DEGRADED_EXECUTION); return;
  }
  if (r->state == SCHEDULER_DISPATCHED) completed(&info,r->ended_at);
}
bool console_session_work_pending(void) {
  if (session.notice_sent < session.notice_size || session.cancel_pending) return true;
  if (session.phase == CONSOLE_PHASE_START) return true;
  if (session.phase == CONSOLE_PHASE_PACE) return timer_now_us() >= session.next_start;
  if (session.phase == CONSOLE_PHASE_GRANT)
    return terminal_get_info().state == TERMINAL_APPLICATION;
  if (session.phase == CONSOLE_PHASE_RECLAIM) {
    el0_context_info_t info;
    return context(&info) && info.reclamation == INSTANCE_RECLAIM_COMPLETE &&
        terminal_get_info().state == TERMINAL_KERNEL;
  }
  return false;
}
void console_session_status(console_supervisor_status_t *s) {
  if (!s) return;
  el0_context_info_t info;
  uint64_t now = timer_now_us();
  *s = (console_supervisor_status_t){
    .automatic = session.automatic,
    .phase = session.phase, .degraded = session.degraded,
    .context = session.process.slot, .instance = session.process.instance,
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
  if (session.process.instance == p->instance && context(&info)) {
    p->reclamation = info.reclamation;
    p->terminal = terminal_get_info().state;
  }
  return true;
}
bool console_session_fault(uint64_t instance, el0_context_fault_t *f) {
  if (!f || instance != session.previous.instance || !session.previous.fault_valid)
    return false;
  *f = session.evidence.fault; return true;
}
bool console_session_timeout(uint64_t instance, el0_context_timeout_t *t) {
  if (!t || instance != session.previous.instance || !session.previous.timeout_valid)
    return false;
  *t = session.evidence.timeout; return true;
}
