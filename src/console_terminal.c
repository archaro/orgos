// SPDX-License-Identifier: MIT
#include "console.h"
#include "console_args.h"
#include "console_commands.h"
#include "el0_context.h"
#include "terminal.h"
#include "timer.h"

static struct {
  bool active;
  bool granted;
  bool revoking;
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
  if (!console_arg_word(&args, "test") ||
      (!console_arg_end(args) && !console_arg_uint(&args, &id)) ||
      !console_arg_end(args) || id >= EL0_CONTEXT_COUNT) {
    console_puts("Usage: terminal [status | test [0|1]]\n");
    return;
  }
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
  diagnostic.id = id;
  diagnostic.instance = info.instance;
  diagnostic.started = timer_now_us();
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
    console_puts("Terminal test: APPLICATION for 5 seconds; "
        "EL1 input disabled.\n");
  }
  if (!diagnostic.revoking &&
      ((diagnostic.granted && now - diagnostic.started >= 5000000U) ||
       (!diagnostic.granted && now - diagnostic.started >= 10000000U))) {
    terminal_revoke();
    diagnostic.revoking = true;
    console_puts("Terminal test: RECLAIM_PENDING (trusted revocation).\n");
  }
}
