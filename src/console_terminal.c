#include "console.h"
#include "console_args.h"
#include "console_commands.h"
#include "el0_context.h"
#include "terminal.h"
#include "timer.h"
#include "application_console_diag.h"
#include "application_diagnostics.h"
#include "console_midi.h"
#include "uart.h"

#if APPLICATION_ACCEPTANCE_DIAGNOSTICS
#include "../userspace/applications/acceptance/acceptance.h"

enum { CLOSE_EXIT = 1, CLOSE_FAULT, CLOSE_RESET, CLOSE_MIDI, CLOSE_DUPLEX };
enum {
  CLOSE_GRANT, CLOSE_OWNER, CLOSE_PEER, CLOSE_REPLACEMENT, CLOSE_RECOVER
};
static struct {
  bool active, failed, peer_ok, peer_started, stale_ok;
  bool lifecycle_ok, restart_ok;
  unsigned int kind, stage, id, steps, failed_stage, failed_phase;
  unsigned int ack_generated;
  uint64_t owned[2], grant_instance, started, granted, transitions;
  uint64_t first_rx_us, last_rx_us, rx_updates, ack_steps;
  int32_t observed_exit;
  uint64_t fault_pc, fault_esr, fault_far;
  console_midi_progress_t first, last;
} acceptance;

static bool acceptance_active(void) { return acceptance.active; }

static void acceptance_fail(unsigned int phase) {
  acceptance.failed = true;
  acceptance.failed_stage = acceptance.stage;
  acceptance.failed_phase = phase;
  terminal_info_t owner = terminal_get_info();
  if (owner.context_id == acceptance.id &&
      owner.instance == acceptance.grant_instance)
    terminal_revoke(); // Explicit FAILURE cleanup, never lifecycle evidence.
  acceptance.stage = CLOSE_RECOVER;
}

static bool acceptance_reconciled(void) {
  terminal_info_t before = terminal_get_info();
  terminal_step(); // Observe real lifecycle reconciliation, without revoke.
  terminal_info_t after = terminal_get_info();
  acceptance.transitions = after.transitions - before.transitions;
  return before.state == TERMINAL_APPLICATION &&
      before.instance == acceptance.grant_instance &&
      (after.state == TERMINAL_RECLAIM_PENDING ||
       after.state == TERMINAL_KERNEL) &&
      (acceptance.transitions == 1 || acceptance.transitions == 2);
}

static void acceptance_cleanup(void) {
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    if (!acceptance.owned[id])
      continue;
    el0_context_info_t info;
    if (!el0_context_get_info(id, &info) ||
        info.instance != acceptance.owned[id]) {
      acceptance.failed = true; // Preserve replacement/retained evidence.
      acceptance.failed_stage = CLOSE_RECOVER;
      acceptance.failed_phase = application_terminal_phase(id);
    } else if (!el0_context_reset(id)) {
      acceptance_fail(application_terminal_phase(id));
      return;
    }
    acceptance.owned[id] = 0;
  }
  acceptance.active = false;
  console_printf("Terminal acceptance: %s (case %u, %u steps, "
      "failed stage/phase %u/%u).\n", acceptance.failed ? "FAIL" : "PASS",
      acceptance.kind, acceptance.steps, acceptance.failed_stage,
      acceptance.failed_phase);
  console_printf("  Live peer: %s; stale replacement: %s; "
      "automatic lifecycle reclaim: %s (%llu transitions); restart: %s\n",
      acceptance.peer_ok ? "PASS" : "not exercised",
      acceptance.stale_ok ? "PASS" : "not exercised",
      acceptance.lifecycle_ok ? "PASS" : "not exercised",
      (unsigned long long)acceptance.transitions,
      acceptance.restart_ok ? "PASS" : "not exercised");
  if (acceptance.lifecycle_ok && acceptance.kind != CLOSE_RESET) {
    if (acceptance.kind == CLOSE_FAULT)
      console_printf("  Owned text-store fault: PC=%llx ESR=%llx FAR=%llx\n",
          (unsigned long long)acceptance.fault_pc,
          (unsigned long long)acceptance.fault_esr,
          (unsigned long long)acceptance.fault_far);
    else
      console_printf("  Retained APPLICATION_EXIT status: %d; "
          "claim released\n",
          (int)acceptance.observed_exit);
  }
  if (acceptance.kind >= CLOSE_MIDI) {
    console_printf("  MIDI overlap: RX %llu -> %llu, mismatches %llu; "
        "%llu progress samples over %llu us; %llu ACK polls\n",
        (unsigned long long)acceptance.first.received,
        (unsigned long long)acceptance.last.received,
        (unsigned long long)acceptance.last.mismatches,
        (unsigned long long)acceptance.rx_updates,
        (unsigned long long)(acceptance.last_rx_us - acceptance.first_rx_us),
        (unsigned long long)acceptance.ack_steps);
    if (acceptance.kind == CLOSE_DUPLEX)
      console_printf("  MIDI output accepted during workload: %u -> %u "
          "(external delivery requires capture)\n",
          acceptance.ack_generated, acceptance.last.generated);
    else
      console_puts("  MIDI output: not requested in this case\n");
  }
}

static void acceptance_command(const char *args, bool busy) {
  unsigned int kind = console_arg_word(&args, "exit") ? CLOSE_EXIT :
      console_arg_word(&args, "fault") ? CLOSE_FAULT :
      console_arg_word(&args, "reset") ? CLOSE_RESET :
      console_arg_word(&args, "midi") ? CLOSE_MIDI :
      console_arg_word(&args, "duplex") ? CLOSE_DUPLEX : 0;
  unsigned int id = 0;
  if (!kind || (!console_arg_end(args) && !console_arg_uint(&args, &id)) ||
      id >= EL0_CONTEXT_COUNT || !console_arg_end(args)) {
    console_puts("Usage: terminal acceptance "
        "exit|fault|reset|midi|duplex [0|1]\n");
    return;
  }
  if (busy || acceptance.active || !terminal_kernel_input_allowed() ||
      !el0_context_foreground_quiescent()) {
    console_puts("Terminal acceptance refused: busy.\n");
    return;
  }
  for (unsigned int p = 0; p < EL0_CONTEXT_COUNT; p++) {
    el0_context_info_t info;
    if (!el0_context_get_info(p, &info) || info.state != EL0_CONTEXT_EMPTY) {
      console_puts("Terminal acceptance refused: both slots must be EMPTY.\n");
      return;
    }
  }
  if (kind >= CLOSE_MIDI) {
    console_midi_progress_t p = console_midi_progress();
    if (!p.receiving || p.expected != 600 || p.received || p.mismatches ||
        p.generating) {
      console_puts("Arm automatic RX verification for 600 first; "
          "no existing generator may be running.\n");
      return;
    }
  }
  acceptance = (typeof(acceptance)){.active = true, .kind = kind, .id = id,
    .stage = CLOSE_GRANT, .started = timer_now_us()};
  unsigned int mode = kind == CLOSE_FAULT ? ACCEPTANCE_TERMINAL_FAULT :
      kind >= CLOSE_MIDI ? ACCEPTANCE_TERMINAL_MIDI : ACCEPTANCE_TERMINAL_EXIT;
  for (unsigned int p = 0; p < EL0_CONTEXT_COUNT; p++) {
    el0_context_info_t info;
    if (!el0_context_start_application(p) || !el0_context_get_info(p, &info)) {
      acceptance_fail(0);
      return;
    }
    acceptance.owned[p] = info.instance;
    if (!application_terminal_prepare(p,
        p == id ? mode : ACCEPTANCE_TERMINAL_DENIED)) {
      acceptance_fail(0);
      return;
    }
  }
  acceptance.grant_instance = acceptance.owned[id];
  if (kind == CLOSE_DUPLEX)
    console_midi_command("port generate start 2 600 100");
  console_puts("Terminal acceptance setup: binary tool required except reset; "
      "60-second cooperative limit.\n");
  if (!terminal_request_grant(id))
    acceptance_fail(0);
}

static void acceptance_service(void) {
  if (!el0_context_foreground_quiescent())
    return;
  terminal_info_t owner = terminal_get_info();
  uint64_t now = timer_now_us();
  if (acceptance.stage == CLOSE_RECOVER) {
    if (owner.state == TERMINAL_KERNEL)
      acceptance_cleanup();
    return;
  }
  if (acceptance.stage == CLOSE_GRANT) {
    if (owner.state != TERMINAL_APPLICATION) {
      if (now - acceptance.started >= 10000000U)
        acceptance_fail(0);
      return;
    }
    acceptance.granted = now;
    acceptance.first = acceptance.last = console_midi_progress();
    if (acceptance.kind >= CLOSE_MIDI &&
        (!acceptance.first.receiving || acceptance.first.received ||
         (acceptance.kind == CLOSE_DUPLEX &&
          (!acceptance.first.generating ||
           acceptance.first.requested != 600)))) {
      acceptance_fail(0);
      return;
    }
    acceptance.stage = CLOSE_OWNER;
  }
  if (now - acceptance.granted >= 60000000U || acceptance.steps >= 60000U) {
    acceptance_fail(application_terminal_phase(acceptance.id));
    return;
  }
  unsigned int id = acceptance.id;
  if (acceptance.kind == CLOSE_RESET && acceptance.stage == CLOSE_OWNER) {
    // Deliberately defer reconciliation only across reset/admission and
    // ONE genuine replacement claim in this same foreground invocation.
    // No ordinary input consumer or second EL0 entry can intervene.
    if (!el0_context_reset(id)) { acceptance_fail(0); return; }
    acceptance.owned[id] = 0;
    el0_context_info_t fresh;
    if (!el0_context_start_application(id) ||
        !el0_context_get_info(id, &fresh)) {
      acceptance_fail(0); return;
    }
    acceptance.owned[id] = fresh.instance;
    if (fresh.instance == acceptance.grant_instance ||
        !application_terminal_prepare(id, ACCEPTANCE_TERMINAL_DENIED)) {
      acceptance_fail(0); return;
    }
    acceptance.steps++;
    application_terminal_event_t event = application_terminal_step(id,
        fresh.instance, false);
    owner = terminal_get_info();
    bool stale = event == APP_TERM_MORE &&
        application_terminal_phase(id) == ACCEPTANCE_TERM_DENIED_FIRST &&
        owner.state == TERMINAL_APPLICATION &&
        owner.instance == acceptance.grant_instance &&
        !terminal_kernel_input_allowed();
    bool reconciled = acceptance_reconciled(); // Immediately restore policy.
    if (!stale || !reconciled) { acceptance_fail(0); return; }
    acceptance.lifecycle_ok = true;
    acceptance.stage = CLOSE_REPLACEMENT;
    return;
  }
  bool peer = acceptance.stage == CLOSE_PEER;
  unsigned int running = peer ? 1U - id : id;
  if (peer && !acceptance.peer_started) {
    // Observe, never consume: the first denied READ must face queued owner
    // input. Only the IRQ can append while both ordinary consumers are off.
    if (!uart_has_data())
      return;
    acceptance.peer_started = true;
  }
  acceptance.steps++;
  application_terminal_event_t event = application_terminal_step(running,
      acceptance.owned[running], !peer && !acceptance.peer_ok &&
      acceptance.stage != CLOSE_REPLACEMENT);
  if (acceptance.kind >= CLOSE_MIDI) {
    console_midi_progress_t p = console_midi_progress();
    if (p.received > acceptance.last.received) {
      if (!acceptance.rx_updates)
        acceptance.first_rx_us = now;
      acceptance.last_rx_us = now;
      acceptance.rx_updates++;
    }
    acceptance.last = p;
    if (application_terminal_phase(id) == ACCEPTANCE_TERM_ACK) {
      if (!acceptance.ack_steps)
        acceptance.ack_generated = p.generated;
      acceptance.ack_steps++;
    }
  }
  if (event == APP_TERM_FAILED) {
    acceptance_fail(application_terminal_phase(running));
    return;
  }
  if (event == APP_TERM_INPUT_PENDING) {
    acceptance.stage = CLOSE_PEER;
    return;
  }
  if (event == APP_TERM_DENIED_DONE) {
    if (acceptance.stage == CLOSE_REPLACEMENT) {
      acceptance.stale_ok = true;
      acceptance.stage = CLOSE_RECOVER;
    } else {
      acceptance.peer_ok = true;
      acceptance.stage = CLOSE_OWNER;
    }
    return;
  }
  if (event == APP_TERM_EXITED || event == APP_TERM_FAULTED) {
    if (event == APP_TERM_EXITED) {
      el0_context_info_t exited;
      if (!el0_context_get_info(id, &exited)) { acceptance_fail(0); return; }
      acceptance.observed_exit = exited.exit_status;
    } else {
      el0_context_fault_t fault;
      if (!el0_context_get_fault(id, &fault)) { acceptance_fail(0); return; }
      acceptance.fault_pc = fault.frame.elr;
      acceptance.fault_esr = fault.frame.esr;
      acceptance.fault_far = fault.frame.far;
    }
    acceptance.lifecycle_ok = acceptance_reconciled();
    if (!acceptance.lifecycle_ok) { acceptance_fail(0); return; }
    if (acceptance.kind >= CLOSE_MIDI) {
      console_midi_progress_t p = acceptance.last;
      bool ok = p.receiving && p.received == 600 && !p.mismatches &&
          acceptance.rx_updates >= 2 && acceptance.ack_steps >= 100 &&
          acceptance.last_rx_us - acceptance.first_rx_us >= 5000000U;
      if (acceptance.kind == CLOSE_DUPLEX)
        ok &= p.generated_complete && p.generated == 600 &&
            p.generated >= acceptance.ack_generated &&
            p.generated - acceptance.ack_generated >= 500;
      if (!ok) { acceptance_fail(ACCEPTANCE_TERM_ACK); return; }
    }
    if (event == APP_TERM_EXITED) {
      el0_context_info_t fresh;
      if (!el0_context_start_application(id) ||
          !el0_context_get_info(id, &fresh)) {
        acceptance_fail(ACCEPTANCE_TERM_EXIT_CALL); return;
      }
      acceptance.restart_ok = fresh.instance != acceptance.owned[id] &&
          fresh.state == EL0_CONTEXT_READY;
      acceptance.owned[id] = fresh.instance; // Remember before cleanup.
      if (!acceptance.restart_ok) { acceptance_fail(0); return; }
    }
    acceptance.stage = CLOSE_RECOVER;
  }
}
#else
static bool acceptance_active(void) { return false; }
static void acceptance_command(const char *args, bool busy) {
  (void)args; (void)busy;
  console_puts("Terminal acceptance: UNAVAILABLE (acceptance contract).\n");
}
static void acceptance_service(void) { }
#endif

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
  if (console_arg_word(&args, "acceptance")) {
    acceptance_command(args, diagnostic.active);
    return;
  }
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
        "ipc [0|1] | api [0|1] | acceptance ...]\n");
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
  if (diagnostic.active || acceptance_active() ||
      !terminal_kernel_input_allowed() ||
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
  if (acceptance_active()) {
    acceptance_service();
    return;
  }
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
