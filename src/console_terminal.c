#include "console.h"
#include "console_args.h"
#include "console_commands.h"
#include "terminal.h"
#include "console_terminal.h"
#include "el0_context.h"
#include "syscall.h"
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
    // EXIT already happened; let terminal_step detect the lifecycle end.
    session.outcome = "exited";
    session.phase = SESSION_RECLAIM;
  } else if (info.state == EL0_CONTEXT_FAULTED) {
    session.outcome = "faulted (evidence retained)";
    session.phase = SESSION_RECLAIM;
  } else if (info.kernel_failures) {
    stop_session("execution checks failed");
  }
}

void console_terminal_step(void) {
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
      terminal_step();
    } else if (owner.state != TERMINAL_GRANT_PENDING) {
      stop_session("terminal grant failed");
    }
  }
  if (session.phase == SESSION_RECLAIM) {
    // One bounded reconciliation attempt per foreground boundary. A failed
    // mechanism uses normal reclamation, never direct EL1 input enablement.
    // The loop's initial step already handles a previously pending reclaim.
    owner = terminal_get_info();
    if (owner.state == TERMINAL_KERNEL) {
      console_printf("\nEL0 console %u instance %llu: %s",
          session.id, (unsigned long long)session.instance, session.outcome);
      if (session.exited)
        console_printf(" (status %d)", (int)session.status);
      console_putc('\n');
      session.phase = SESSION_FINISHED; // Report once; retain context evidence.
    }
  }
}

static void launch_console(unsigned int id) {
#if !EMBEDDED_APPLICATION_IS_CONSOLE
  (void)id;
  console_puts("Console launch unavailable: build with APP=console.\n");
#else
  el0_context_info_t info;
  if ((session.phase != SESSION_IDLE && session.phase != SESSION_FINISHED) ||
      terminal_get_info().state != TERMINAL_KERNEL ||
      !el0_context_foreground_quiescent() ||
      !el0_context_get_info(id, &info) || info.state != EL0_CONTEXT_EMPTY) {
    console_puts("Cannot launch console: requires KERNEL, quiescence and EMPTY slot.\n");
    return;
  }
  if (!el0_context_start_application(id)) {
    console_puts("Cannot admit console application.\n");
    return;
  }
  el0_context_get_info(id, &info);
  uint64_t instance = info.instance;
  if (!terminal_request_grant(id)) {
    // No accepted grant: clean up only this admission, without touching RX.
    if (el0_context_get_info(id, &info) && info.instance == instance)
      el0_context_reset(id);
    console_puts("Cannot request console terminal grant.\n");
    return;
  }
  session.id = id;
  session.instance = instance;
  session.outcome = NULL;
  session.status = 0;
  session.exited = false;
  session.phase = SESSION_GRANT;
#endif
}

static const char *state_name(terminal_state_t state) {
  switch (state) {
    case TERMINAL_KERNEL: return "KERNEL";
    case TERMINAL_GRANT_PENDING: return "GRANT_PENDING";
    case TERMINAL_APPLICATION: return "APPLICATION";
    case TERMINAL_RECLAIM_PENDING: return "RECLAIM_PENDING";
  }
  return "INVALID";
}

void cmd_terminal(const char *args) {
  if (console_arg_word(&args, "console")) {
    unsigned int id = 0;
    if ((!console_arg_end(args) && !console_arg_uint(&args, &id)) ||
        id >= EL0_CONTEXT_COUNT || !console_arg_end(args)) {
      console_puts("Usage: terminal console [0|1]\n");
      return;
    }
    launch_console(id);
    return;
  }
  if (!console_arg_end(args) && !console_arg_command(&args, "status")) {
    console_puts("Usage: terminal [status | console [0|1]]\n");
    return;
  }
  terminal_info_t info = terminal_get_info();
  console_printf("Terminal: %s\n", state_name(info.state));
  if (info.instance)
    console_printf("  Context %u, instance %llu\n", info.context_id,
        (unsigned long long)info.instance);
  console_printf("  Recovery guard: %s; guard bytes: %u\n",
      console_recovery_active() ? "Yes" : "No", console_recovery_discards());
}
