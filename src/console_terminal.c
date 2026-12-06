#include "console.h"
#include "console_args.h"
#include "console_commands.h"
#include "el0_context.h"
#include "terminal.h"
#include "timer.h"
#include "application_console_diag.h"
#include "application_diagnostics.h"

static struct {
  bool active;
  bool granted;
  bool revoking;
  bool raw;
  bool api;
  bool passed;
  unsigned int steps;
  unsigned int id;
  uint64_t instance;
  uint64_t started;
} diagnostic;

static const char *state_name(terminal_state_t state) {
  switch (state) {
    case TERMINAL_KERNEL: return "KERNEL";
    case TERMINAL_GRANT_PENDING: return "GRANT_PENDING";
    case TERMINAL_APPLICATION: return "APPLICATION";
    case TERMINAL_RECLAIM_PENDING: return "RECLAIM_PENDING";
  }
  return "INVALID";
}

static void diagnostic_cleanup(void) {
  el0_context_info_t context;
  bool same = el0_context_get_info(diagnostic.id, &context) &&
      context.instance == diagnostic.instance;
  if (same && !el0_context_reset(diagnostic.id))
    return;
  diagnostic.active = false;
  if (diagnostic.raw)
    console_printf("Console %s acceptance: %s (%u entries; "
        "EL0 reply/input checks%s).\n", diagnostic.api ? "API" : "IPC",
        diagnostic.passed ? "PASS" : "FAIL", diagnostic.steps,
        diagnostic.api ? " and returning errors" :
        " and production transport cases");
  console_puts(same ? "Terminal test: test-owned context reset to EMPTY.\n" :
      "Terminal test: replaced context preserved; cleanup skipped.\n");
}

void cmd_terminal(const char *args) {
  if (console_arg_end(args) || console_arg_command(&args, "status")) {
    terminal_info_t info = terminal_get_info();
    console_printf("Terminal: %s\n", state_name(info.state));
    if (info.instance)
      console_printf("  Context %u, instance %llu\n", info.context_id,
          (unsigned long long)info.instance);
    console_printf("  Recovery guard: %s; guard bytes: %u\n",
        console_recovery_active() ? "Yes" : "No",
        console_recovery_discards());
    return;
  }
  unsigned int id = 0;
  bool api = console_arg_word(&args, "api");
  bool raw = api || console_arg_word(&args, "ipc");
  if ((!raw && !console_arg_word(&args, "test")) ||
      (!console_arg_end(args) && !console_arg_uint(&args, &id)) ||
      !console_arg_end(args) || id >= EL0_CONTEXT_COUNT) {
    console_puts("Usage: terminal [status | test [0|1] | "
        "ipc [0|1] | api [0|1]]\n");
    return;
  }
#if !APPLICATION_ACCEPTANCE_DIAGNOSTICS
  if (raw) {
    console_printf("Console %s acceptance: UNAVAILABLE "
        "(acceptance contract).\n",
        api ? "API" : "IPC");
    return;
  }
#endif
  el0_context_info_t info;
  if (diagnostic.active || !terminal_kernel_input_allowed() ||
      !el0_context_foreground_quiescent() ||
      !el0_context_get_info(id, &info) || info.state != EL0_CONTEXT_EMPTY ||
      !el0_context_start_application(id)) {
    console_puts("Terminal test refused: needs an EMPTY slot and idle "
        "kernel terminal.\n");
    return;
  }
  el0_context_get_info(id, &info);
  diagnostic.active = true;
  diagnostic.granted = diagnostic.revoking = false;
  diagnostic.raw = raw;
  diagnostic.api = api;
  diagnostic.passed = false;
  diagnostic.steps = 0;
  diagnostic.id = id;
  diagnostic.instance = info.instance;
  diagnostic.started = timer_now_us();
  if (raw && !application_console_prepare(id, api)) {
    diagnostic_cleanup();
    return;
  }
  if (raw)
    console_printf("Console %s: after the EL0 READY marker, send %s "
        "WITHOUT Enter.\nInput is raw and not echoed; 30-second limit.\n",
        api ? "API" : "IPC", api ? "api!" : "uart");
  if (!terminal_request_grant(id)) {
    // Only the just-admitted test instance may be reset.
    if (el0_context_get_info(id, &info) &&
        info.instance == diagnostic.instance && el0_context_reset(id))
      diagnostic.active = false;
    console_puts("Terminal test grant rejected.\n");
    return;
  }
  console_printf("Terminal test: GRANT_PENDING, context %u, instance %llu\n",
      id, (unsigned long long)diagnostic.instance);
}

void console_terminal_service(void) {
  if (!diagnostic.active || !el0_context_foreground_quiescent())
    return;
  terminal_info_t info = terminal_get_info();
  if (info.state == TERMINAL_KERNEL || (info.instance &&
      (info.context_id != diagnostic.id ||
       info.instance != diagnostic.instance))) {
    // Another trusted coordinator may have reclaimed/replaced the test.
    // Never revoke that coordinator's unrelated terminal association.
    diagnostic_cleanup();
    return;
  }
  uint64_t now = timer_now_us();
  if (info.state == TERMINAL_APPLICATION && !diagnostic.granted) {
    diagnostic.granted = true;
    diagnostic.started = now;
    if (!diagnostic.raw)
      console_puts("Terminal test: APPLICATION for 5 seconds; "
          "EL1 input disabled.\n");
  }
  if (diagnostic.raw && info.state == TERMINAL_APPLICATION &&
      !diagnostic.revoking) {
    application_console_step_t result = APP_CONSOLE_FAILED;
    if (now - diagnostic.started < 30000000U && diagnostic.steps < 30000U) {
      diagnostic.steps++;
      result = application_console_step(diagnostic.id, diagnostic.instance);
      terminal_step(); // Reconcile after this one genuine entry/service.
    }
    if (result != APP_CONSOLE_MORE) {
      diagnostic.passed = result == APP_CONSOLE_DONE;
      terminal_revoke();
      diagnostic.revoking = true;
    }
    return; // Stay quiet throughout the measured byte-stream exchange.
  }
  if (!diagnostic.revoking &&
      ((diagnostic.granted && !diagnostic.raw &&
        now - diagnostic.started >= 5000000U) ||
       (!diagnostic.granted && now - diagnostic.started >= 10000000U))) {
    terminal_revoke();
    diagnostic.revoking = true;
    if (!diagnostic.raw)
      console_puts("Terminal test: RECLAIM_PENDING (trusted revocation).\n");
  }
}
