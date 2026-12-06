// SPDX-License-Identifier: MIT
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "el0_context.h"
#include "terminal.h"
#include "../userspace/applications/acceptance/acceptance.h"

static void *active, *kernel_return, *servicing;
static bool serial_active;
static bool el0_test_active(void) { return serial_active; }
#include "quiescence.c"
#include "../src/terminal.c"
#include "../src/console.c"
#include "../src/console_terminal.c"
#include "../src/ipc_echo.c"
#if APPLICATION_ACCEPTANCE_DIAGNOSTICS
#define APP_ACCEPTANCE_STORE 0x1000
#define APP_ACCEPTANCE_ENTRY 0x2000
#include "terminal_fault_oracle.c"
#endif

static el0_context_info_t slots[2];
static bool environments[2];
static unsigned int claim_id, resets, starts;
static uint64_t next_instance, now;
static uint8_t input[4096];
static unsigned int input_head, input_tail, reads, discards, discarded;
static bool hardware_empty, replace_at_boundary, arrive_at_boundary;
static char output[32768];
static size_t output_length;
static unsigned int commands_run;
static bool grant_in_handler;
static unsigned int receive_inject_at;

// Coordinator tests substitute one bounded application step, not real EL0.
static bool raw_available;
static bool api_prepared;
static unsigned int raw_entries;
static application_console_step_t raw_result;
static console_midi_progress_t midi_progress;
static application_terminal_event_t closure_result;
static unsigned int closure_calls, closure_phase;
static unsigned int closure_mode[2];
console_midi_progress_t console_midi_progress(void) { return midi_progress; }
bool application_terminal_prepare(unsigned int id, unsigned int mode) {
  closure_mode[id] = mode;
  closure_phase = 0;
  return true;
}
unsigned int application_terminal_phase(unsigned int id) {
  (void)id;
  return closure_phase;
}
application_terminal_event_t application_terminal_step(unsigned int id,
    uint64_t instance, bool pause_input) {
  (void)pause_input;
  assert(slots[id].instance == instance);
  closure_calls++;
#if APPLICATION_ACCEPTANCE_DIAGNOSTICS
  if (acceptance.kind == CLOSE_RESET && acceptance.stage == CLOSE_OWNER) {
    slots[id].state = EL0_CONTEXT_SYSCALL;
    servicing = &slots[id]; claim_id = id;
    assert(!terminal_syscall_authorized(id));
    servicing = NULL;
    slots[id].state = EL0_CONTEXT_YIELDED;
    closure_phase = ACCEPTANCE_TERM_DENIED_FIRST;
    return APP_TERM_MORE;
  }
#endif
  if (closure_result == APP_TERM_INPUT_PENDING)
    slots[id].state = EL0_CONTEXT_SYSCALL;
  else
    slots[id].state = closure_result == APP_TERM_EXITED ? EL0_CONTEXT_EXITED :
        closure_result == APP_TERM_FAULTED ? EL0_CONTEXT_FAULTED :
        EL0_CONTEXT_YIELDED;
  if (closure_result == APP_TERM_EXITED) {
    slots[id].completion_reason = EL0_COMPLETION_APPLICATION_EXIT;
    slots[id].exit_status = ACCEPTANCE_TERMINAL_STATUS;
  }
  return closure_result;
}
bool el0_context_get_fault(unsigned int id, el0_context_fault_t *fault) {
  if (slots[id].state != EL0_CONTEXT_FAULTED)
    return false;
  *fault = (el0_context_fault_t){.context_id = id, .far_valid = true};
  fault->frame.elr = 0x1000;
  fault->frame.esr = 0x9200004f;
  fault->frame.far = 0x2000;
  return true;
}
bool application_console_prepare(unsigned int id, bool api) {
  (void)id;
  api_prepared = api;
  return raw_available;
}
application_console_step_t application_console_step(unsigned int id,
    uint64_t instance) {
  assert(owner.state == TERMINAL_APPLICATION && id == owner.context_id &&
      instance == owner.instance);
  raw_entries++;
  return raw_result;
}

bool el0_context_get_info(unsigned int id, el0_context_info_t *info) {
  *info = (el0_context_info_t){0};
  if (id >= 2)
    return false;
  *info = slots[id];
  return true;
}

bool el0_context_user_memory_ready(unsigned int id) {
  return id < 2 && environments[id] && !active && !kernel_return &&
      !serial_active && (slots[id].state == EL0_CONTEXT_READY ||
      slots[id].state == EL0_CONTEXT_YIELDED ||
      slots[id].state == EL0_CONTEXT_SYSCALL);
}

bool el0_context_syscall_owned(unsigned int id) {
  return id < 2 && servicing && claim_id == id &&
      slots[id].state == EL0_CONTEXT_SYSCALL &&
      el0_context_user_memory_ready(id);
}

bool el0_context_start_application(unsigned int id) {
  if (id >= 2 || !el0_context_foreground_quiescent() ||
      (slots[id].state != EL0_CONTEXT_EMPTY &&
       slots[id].state != EL0_CONTEXT_EXITED))
    return false;
  slots[id] = (el0_context_info_t){.state = EL0_CONTEXT_READY,
    .workload = EL0_WORKLOAD_APPLICATION, .instance = ++next_instance};
  starts++;
  return true;
}

bool el0_context_reset(unsigned int id) {
  assert(id < 2 && el0_context_foreground_quiescent());
  slots[id] = (el0_context_info_t){0};
  resets++;
  return true;
}

bool uart_rx_discard_pending(void) {
  discards++;
  discarded += input_head - input_tail;
  input_tail = input_head;
  if (hardware_empty && replace_at_boundary) {
    slots[owner.context_id].instance = ++next_instance;
    replace_at_boundary = false;
  }
  if (hardware_empty && arrive_at_boundary) {
    input[input_head++] = 'z';
    arrive_at_boundary = false;
  }
  return hardware_empty;
}

bool uart_try_getc(uint8_t *value) {
  reads++;
  if (receive_inject_at && reads == receive_inject_at) {
    input[input_head++] = 0xe7;
    receive_inject_at = 0;
  }
  if (input_head == input_tail)
    return false;
  *value = input[input_tail++];
  return true;
}
bool uart_has_data(void) { return input_head != input_tail; }

void uart_putc(char c) {
  assert(output_length + 1 < sizeof(output));
  output[output_length++] = c;
  output[output_length] = 0;
}

uint64_t timer_now_us(void) { return now; }
uint64_t timer_uptime_us(void) { return now; }

#define COMMAND(name) void name(const char *args) { \
  (void)args; commands_run++; }
COMMAND(cmd_pci)
COMMAND(cmd_dma)
COMMAND(cmd_usb)
COMMAND(cmd_fdt)
COMMAND(cmd_physmem)
COMMAND(cmd_page)
COMMAND(cmd_cache)
COMMAND(cmd_el0)
COMMAND(cmd_el0ctx)
COMMAND(cmd_usermem)
COMMAND(cmd_syscall)
COMMAND(cmd_ipc)
COMMAND(cmd_kmap)
COMMAND(cmd_irq)
COMMAND(cmd_svc)
void console_midi_command(const char *args) {
  commands_run++;
  if (!strcmp(args, "port generate start 2 600 100")) {
    midi_progress.generating = true;
    midi_progress.generated_complete = false;
    midi_progress.requested = 600;
    midi_progress.generated = 0;
  }
}

void cmd_memory(const char *args) {
  commands_run++;
  if (grant_in_handler) {
    assert(!strcmp(args, "borrowed argument"));
    assert(terminal_request_grant(0));
    terminal_step();
    assert(!strcmp(args, "borrowed argument"));
  }
}

static void reset_test(void) {
  owner = (terminal_info_t){0};
  memset(&diagnostic, 0, sizeof(diagnostic));
  memset(slots, 0, sizeof(slots));
  active = kernel_return = servicing = NULL;
  serial_active = false;
  environments[0] = environments[1] = true;
  next_instance = now = 0;
  claim_id = resets = starts = 0;
  input_head = input_tail = reads = discards = discarded = 0;
  receive_inject_at = 0;
  raw_available = false;
  api_prepared = false;
  raw_entries = 0;
  raw_result = APP_CONSOLE_MORE;
#if APPLICATION_ACCEPTANCE_DIAGNOSTICS
  acceptance = (typeof(acceptance)){0};
#endif
  midi_progress = (console_midi_progress_t){0};
  closure_result = APP_TERM_MORE;
  closure_calls = closure_phase = 0;
  output_length = commands_run = 0;
  output[0] = 0;
  hardware_empty = true;
  replace_at_boundary = arrive_at_boundary = grant_in_handler = false;
  console_length = console_terminal_transitions = console_guard_discards = 0;
  console_last_was_cr = console_line_overflowed = false;
  console_recovery_guard = false;
  memset(console_line, 0, sizeof(console_line));
}

static void feed(const char *text) {
  while (*text) {
    assert(input_head < sizeof(input));
    input[input_head++] = (uint8_t)*text++;
  }
}

static void poll_all(void) {
  unsigned int remaining = input_head - input_tail;
  for (unsigned int i = 0; i < remaining; i++) {
    unsigned int before = reads;
    assert(console_poll());
    assert(reads == before + 1);
  }
}

static void step(void) {
  unsigned int before = discards;
  terminal_step();
  assert(discards <= before + 1);
}

static void granted(unsigned int id) {
  assert(el0_context_start_application(id));
  assert(terminal_request_grant(id));
  assert(owner.state == TERMINAL_GRANT_PENDING);
  step();
  assert(owner.state == TERMINAL_APPLICATION);
}

static void denied_without_effect(unsigned int id) {
  terminal_info_t before = terminal_get_info();
  unsigned int attempts = discards, consumed = input_tail;
  size_t length = console_length;
  bool overflow = console_line_overflowed, cr = console_last_was_cr;
  size_t printed = output_length;
  assert(!terminal_request_grant(id));
  terminal_info_t after = terminal_get_info();
  assert(after.state == before.state && after.instance == before.instance &&
      after.context_id == before.context_id &&
      after.transitions == before.transitions);
  assert(discards == attempts && input_tail == consumed);
  assert(output_length == printed);
  assert(console_length == length && console_line_overflowed == overflow &&
      console_last_was_cr == cr);
}

static void admission_tests(void) {
  reset_test();
  assert(owner.state == TERMINAL_KERNEL && terminal_kernel_input_allowed());
  assert(!terminal_syscall_authorized(0));
  console_length = 17;
  console_line_overflowed = console_last_was_cr = true;
  feed("queued input");
  denied_without_effect(0);
  denied_without_effect(2);
  denied_without_effect(UINT32_MAX);
  assert(el0_context_start_application(0));
  const el0_context_state_t bad[] = {EL0_CONTEXT_EMPTY, EL0_CONTEXT_RUNNING,
    EL0_CONTEXT_SYSCALL, EL0_CONTEXT_EXITED, EL0_CONTEXT_FAULTED};
  for (unsigned int i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
    slots[0].state = bad[i];
    denied_without_effect(0);
  }
  slots[0].state = EL0_CONTEXT_READY;
  slots[0].workload = EL0_WORKLOAD_DIAGNOSTIC;
  denied_without_effect(0);
  slots[0].workload = EL0_WORKLOAD_APPLICATION;
  slots[0].kernel_failures = 1;
  denied_without_effect(0);
  slots[0].kernel_failures = 0;
  environments[0] = false;
  denied_without_effect(0);
  environments[0] = true;
  slots[0].instance = 0;
  denied_without_effect(0);
  slots[0].instance = ++next_instance;
  active = &slots[0];
  denied_without_effect(0);
  active = NULL;
  kernel_return = &slots[0];
  denied_without_effect(0);
  kernel_return = NULL;
  serial_active = true;
  denied_without_effect(0);
  serial_active = false;
  servicing = &slots[1]; // Peer claim: target memory readiness can be true.
  assert(el0_context_user_memory_ready(0));
  denied_without_effect(0);
  servicing = NULL;
  slots[0].state = EL0_CONTEXT_YIELDED;
  assert(terminal_request_grant(0));
  denied_without_effect(0);
  step();
  denied_without_effect(1);
  puts("Terminal admission/quiescence: PASS");
}

static void handover_tests(void) {
  for (unsigned int id = 0; id < 2; id++) {
    reset_test();
    assert(el0_context_start_application(id));
    assert(terminal_request_grant(id));
    hardware_empty = false;
    for (unsigned int i = 0; i < 5; i++) {
      feed("traffic");
      step();
      unsigned int before = reads;
      assert(!console_poll() && reads == before);
      assert(owner.state == TERMINAL_GRANT_PENDING);
      assert(!terminal_syscall_authorized(id));
    }
    assert(discards == 5 && discarded == 35);
    hardware_empty = arrive_at_boundary = true;
    step();
    assert(owner.state == TERMINAL_APPLICATION);
    assert(input_head - input_tail == 1);
    unsigned int before = discards;
    step();
    assert(discards == before && input_head - input_tail == 1);
    assert(!console_poll());
    terminal_revoke();
    assert(owner.state == TERMINAL_RECLAIM_PENDING);
    hardware_empty = false;
    step();
    assert(owner.state == TERMINAL_RECLAIM_PENDING);
    assert(!console_poll());
    hardware_empty = arrive_at_boundary = true;
    step();
    assert(owner.state == TERMINAL_KERNEL && !owner.instance);
    before = discarded;
    assert(console_poll()); // New epoch byte goes to the guard, no flush.
    assert(discarded == before && console_recovery_active());
    assert(console_recovery_discards() == 1);
    step();
    assert(discarded == before);
  }
  reset_test();
  assert(el0_context_start_application(0));
  assert(terminal_request_grant(0));
  replace_at_boundary = arrive_at_boundary = true;
  step();
  assert(owner.state == TERMINAL_RECLAIM_PENDING && discards == 1);
  assert(input_head - input_tail == 1 && !console_poll());
  step();
  assert(owner.state == TERMINAL_KERNEL && discards == 2 && discarded == 1);
  reset_test();
  assert(el0_context_start_application(0));
  assert(terminal_request_grant(0));
  slots[0].state = EL0_CONTEXT_FAULTED;
  step();
  assert(owner.state == TERMINAL_RECLAIM_PENDING && !discards);
  step();
  assert(owner.state == TERMINAL_KERNEL && discards == 1);
  reset_test();
  assert(el0_context_start_application(0));
  assert(terminal_request_grant(0));
  terminal_revoke();
  assert(owner.state == TERMINAL_RECLAIM_PENDING);
  feed("help\r");
  hardware_empty = false;
  step();
  assert(!console_poll());
  hardware_empty = true;
  step();
  assert(owner.state == TERMINAL_KERNEL);
  assert(!console_poll() && console_recovery_active() && !commands_run);
  puts("Terminal bounded handover/epochs/cancellation: PASS");
}

static void lifecycle_tests(void) {
  for (unsigned int id = 0; id < 2; id++) {
    reset_test();
    granted(id);
    assert(!terminal_syscall_authorized(id));
    slots[id].state = EL0_CONTEXT_SYSCALL;
    assert(!terminal_syscall_authorized(id));
    step();
    assert(owner.state == TERMINAL_APPLICATION);
    claim_id = 1U - id;
    servicing = &slots[claim_id];
    assert(!terminal_syscall_authorized(id));
    claim_id = id;
    servicing = &slots[id];
    assert(terminal_syscall_authorized(id));
    assert(!terminal_syscall_authorized(1U - id));
    assert(!terminal_syscall_authorized(UINT32_MAX));
    unsigned int before = discards;
    step();
    assert(discards == before && owner.state == TERMINAL_APPLICATION);
    slots[id].workload = EL0_WORKLOAD_DIAGNOSTIC;
    assert(!terminal_syscall_authorized(id));
    slots[id].workload = EL0_WORKLOAD_APPLICATION;
    slots[id].instance++;
    assert(!terminal_syscall_authorized(id)); // Before any reconciliation.
    slots[id].instance--;
    servicing = NULL;
    slots[id].state = EL0_CONTEXT_YIELDED; // Returning/rejected syscall.
    step();
    assert(owner.state == TERMINAL_APPLICATION);
    slots[id].state = EL0_CONTEXT_RUNNING;
    active = kernel_return = &slots[id];
    step();
    assert(owner.state == TERMINAL_APPLICATION && discards == before);
    active = kernel_return = NULL;
    slots[id].state = EL0_CONTEXT_EXITED;
    assert(!terminal_syscall_authorized(id));
    assert(el0_context_start_application(id)); // Direct restart, no cleanup.
    slots[id].state = EL0_CONTEXT_SYSCALL;
    servicing = &slots[id];
    assert(!terminal_syscall_authorized(id));
    servicing = NULL;
    hardware_empty = false;
    step();
    assert(owner.state == TERMINAL_RECLAIM_PENDING);
  }
  const el0_context_state_t dead[] = {EL0_CONTEXT_EXITED, EL0_CONTEXT_FAULTED,
    EL0_CONTEXT_EMPTY};
  for (unsigned int i = 0; i < sizeof(dead) / sizeof(dead[0]); i++) {
    reset_test();
    granted(0);
    slots[0].state = dead[i];
    assert(!terminal_syscall_authorized(0));
    step();
    assert(owner.state == TERMINAL_KERNEL);
  }
  reset_test();
  granted(0);
  environments[0] = false;
  step();
  assert(owner.state == TERMINAL_KERNEL);
  reset_test();
  granted(0);
  el0_context_reset(0);
  assert(el0_context_start_application(0));
  slots[0].state = EL0_CONTEXT_SYSCALL;
  servicing = &slots[0];
  assert(!terminal_syscall_authorized(0));
  servicing = NULL;
  step();
  assert(owner.state == TERMINAL_KERNEL);
  puts("Terminal authority/lifecycle (simulated): PASS");
}

static unsigned int occurrences(const char *text) {
  unsigned int count = 0;
  const char *p = output;
  while ((p = strstr(p, text))) {
    count++;
    p += strlen(text);
  }
  return count;
}

static void editor_tests(void) {
  const char *delimiters[] = {"\r", "\n", "\r\n"};
  for (unsigned int i = 0; i < 3; i++) {
    reset_test();
    console_start();
    assert(!console_recovery_active() && occurrences("OrgOS> ") == 1);
    feed("old partial");
    poll_all();
    assert(el0_context_start_application(0));
    assert(terminal_request_grant(0));
    assert(!console_poll() && !console_length && !console_line_overflowed &&
        !console_last_was_cr);
    step();
    terminal_revoke();
    step();
    assert(!console_poll() && console_recovery_active());
    assert(occurrences("Terminal returned to EL1.") == 1);
    feed("memory harmless-partial");
    poll_all();
    assert(!commands_run && !console_length);
    assert(!strstr(output, "harmless-partial"));
    feed(delimiters[i]);
    poll_all();
    assert(!console_recovery_active() && occurrences("OrgOS> ") == 2);
    feed("memory\r\n");
    poll_all();
    assert(commands_run == 1 && occurrences("OrgOS> ") == 3);
    assert(occurrences("Terminal returned to EL1.") == 1);
  }
  reset_test();
  assert(el0_context_start_application(0));
  grant_in_handler = true;
  feed("memory borrowed argument\r");
  poll_all();
  assert(owner.state == TERMINAL_APPLICATION && !occurrences("OrgOS> "));
  assert(!console_length);
  reset_test();
  feed("memorz\by\t\r\n");
  poll_all();
  assert(commands_run == 1 && occurrences("OrgOS> ") == 1);
  feed("memorz\177y\n");
  poll_all();
  assert(commands_run == 2);
  for (unsigned int i = 0; i < 260; i++)
    feed("x");
  feed("\b\r");
  poll_all();
  assert(occurrences("Input line too long; command discarded.") == 1);
  assert(commands_run == 2);
  puts("Terminal production editor/recovery guard: PASS");
}

static void diagnostic_tests(void) {
  reset_test();
  feed("terminal test 0\r");
  poll_all();
  assert(owner.state == TERMINAL_GRANT_PENDING && starts == 1);
  assert(!occurrences("OrgOS> ") && !resets);
  step();
  console_terminal_service();
  assert(owner.state == TERMINAL_APPLICATION && diagnostic.granted);
  feed("help\rpartial");
  assert(!console_poll() && !strstr(output, "Available commands"));
  now = 5000000;
  console_terminal_service();
  assert(owner.state == TERMINAL_RECLAIM_PENDING);
  step();
  console_terminal_service();
  assert(resets == 1 && slots[0].state == EL0_CONTEXT_EMPTY);
  assert(!console_poll() && console_recovery_active());
  feed("uptime\r\n");
  poll_all();
  assert(!strstr(output, "OrgOS uptime") && occurrences("OrgOS> ") == 1);
  feed("uptime\r");
  poll_all();
  assert(strstr(output, "OrgOS uptime"));
  reset_test();
  el0_context_start_application(0);
  cmd_terminal("test 0");
  assert(starts == 1 && !resets && owner.state == TERMINAL_KERNEL);
  reset_test();
  cmd_terminal("test 1");
  hardware_empty = false;
  now = 10000000;
  console_terminal_service();
  assert(owner.state == TERMINAL_RECLAIM_PENDING && !resets);
  hardware_empty = true;
  step();
  console_terminal_service();
  assert(resets == 1 && slots[1].state == EL0_CONTEXT_EMPTY);
  reset_test();
  cmd_terminal("test 0");
  step();
  terminal_revoke();
  step();
  el0_context_reset(0);
  el0_context_start_application(0);
  uint64_t replacement = slots[0].instance;
  assert(terminal_request_grant(0));
  step();
  console_terminal_service();
  assert(owner.state == TERMINAL_APPLICATION &&
      slots[0].instance == replacement && resets == 1);
  assert(!diagnostic.active);
  puts("Terminal finite foreground diagnostic: PASS");
}

static void echo_regression(void) {
  unsigned char request[] = {0, 0x80, 0xff, '\r', '\n'}, reply[8];
  memset(reply, 0xa5, sizeof(reply));
  ipc_result_t result = ipc_echo(0, IPC_ECHO, request, sizeof(request),
      reply, sizeof(reply));
  assert(result.status == SYSCALL_OK && result.length == sizeof(request));
  assert(!memcmp(request, reply, sizeof(request)) && reply[5] == 0xa5);
  memset(reply, 0xa5, sizeof(reply));
  result = ipc_echo(1, IPC_ECHO, request, sizeof(request), reply, 4);
  assert(result.status == SYSCALL_ENOBUFS && !result.length);
  for (unsigned int i = 0; i < sizeof(reply); i++)
    assert(reply[i] == 0xa5);
  result = ipc_echo(0, UINT64_C(1) << 32, request, 0, reply, 0);
  assert(result.status == SYSCALL_ENOSYS && !result.length);
  puts("Existing production echo handler: PASS");
}

static void raw_coordinator_tests(void) {
#if APPLICATION_ACCEPTANCE_DIAGNOSTICS
  reset_test();
  raw_available = true;
  feed("terminal ipc 0\r");
  poll_all();
  assert(owner.state == TERMINAL_GRANT_PENDING && !raw_entries);
  hardware_empty = false;
  step();
  console_terminal_service();
  assert(!raw_entries);
  hardware_empty = true;
  step();
  size_t printed = output_length;
  console_terminal_service();
  assert(raw_entries == 1 && output_length == printed);
  console_terminal_service();
  assert(raw_entries == 2 && output_length == printed);
  raw_result = APP_CONSOLE_DONE;
  console_terminal_service();
  assert(raw_entries == 3 && owner.state == TERMINAL_RECLAIM_PENDING);
  assert(output_length == printed && !resets);
  step();
  console_terminal_service();
  assert(resets == 1 && strstr(output, "Console IPC acceptance: PASS"));
  assert(!console_poll() && console_recovery_active());
  for (unsigned int limit = 0; limit < 2; limit++) {
    reset_test();
    raw_available = true;
    cmd_terminal("ipc 1");
    step();
    console_terminal_service();
    if (limit)
      diagnostic.steps = 30000;
    else
      now = 30000000;
    console_terminal_service();
    assert(raw_entries == 1 && owner.state == TERMINAL_RECLAIM_PENDING);
    step();
    console_terminal_service();
    assert(strstr(output, "Console IPC acceptance: FAIL") && resets == 1);
  }
  puts("Raw coordinator grant gate/entry budget/limits/recovery: PASS");
  for (unsigned int id = 0; id < 2; id++) {
    reset_test();
    raw_available = true;
    cmd_terminal(id ? "api 1" : "api 0");
    assert(api_prepared && !raw_entries &&
        owner.state == TERMINAL_GRANT_PENDING);
    console_terminal_service();
    assert(!raw_entries);
    step();
    size_t printed = output_length;
    console_terminal_service();
    assert(raw_entries == 1 && output_length == printed);
    raw_result = APP_CONSOLE_DONE;
    console_terminal_service();
    assert(raw_entries == 2 && owner.state == TERMINAL_RECLAIM_PENDING);
    step();
    console_terminal_service();
    assert(resets == 1 && strstr(output, "Console API acceptance: PASS"));
    assert(!console_poll() && console_recovery_active());
  }
  puts("API coordinator both slots/grant gate/recovery: PASS");
#endif
}

static void closure_coordinator_tests(void) {
#if APPLICATION_ACCEPTANCE_DIAGNOSTICS
  el0_context_fault_t f = {.context_id = 0, .far_valid = true};
  f.frame = (exception_frame_t){.vector = 8, .elr = APP_ACCEPTANCE_STORE,
    .far = APP_ACCEPTANCE_ENTRY, .esr = 0x9200004f,
    .sp = EL0_STACK_TOP - 16, .sp_el0 = EL0_STACK_TOP - 16};
  assert(terminal_fault_expected(0, ACCEPTANCE_TERMINAL_FAULT, true, &f));
  assert(!terminal_fault_expected(0, ACCEPTANCE_TERMINAL_FAULT, false, &f));
  assert(!terminal_fault_expected(1, ACCEPTANCE_TERMINAL_FAULT, true, &f));
  f.frame.esr = 0xf2000000; // A sentinel BRK must never satisfy this oracle.
  assert(!terminal_fault_expected(0, ACCEPTANCE_TERMINAL_FAULT, true, &f));
  f.frame.esr = 0x9200004f;
  f.frame.elr++;
  assert(!terminal_fault_expected(0, ACCEPTANCE_TERMINAL_FAULT, true, &f));
  f.frame.elr--;
  f.frame.far++;
  assert(!terminal_fault_expected(0, ACCEPTANCE_TERMINAL_FAULT, true, &f));
  puts("Production fault oracle rejects wrong evidence (synthetic): PASS");
  for (unsigned int fault = 0; fault < 2; fault++) {
    reset_test();
    cmd_terminal(fault ? "acceptance fault 1" : "acceptance exit 0");
    assert(starts == 2 && owner.state == TERMINAL_GRANT_PENDING);
    step();
    closure_result = APP_TERM_INPUT_PENDING;
    console_terminal_service();
    assert(closure_calls == 1 && acceptance.stage == CLOSE_PEER);
    console_terminal_service();
    assert(closure_calls == 1); // Wait for queued input without consuming.
    feed("binary");
    closure_result = APP_TERM_DENIED_DONE;
    console_terminal_service();
    assert(closure_calls == 2 && acceptance.peer_ok);
    closure_result = APP_TERM_VERIFIED;
    console_terminal_service();
    assert(closure_calls == 3);
    closure_result = fault ? APP_TERM_FAULTED : APP_TERM_EXITED;
    console_terminal_service();
    assert(closure_calls == 4 && owner.state == TERMINAL_KERNEL &&
        acceptance.lifecycle_ok && acceptance.transitions == 2);
    assert(acceptance.restart_ok == !fault);
    console_terminal_service();
    assert(resets == 2 && !acceptance.active);
    assert(strstr(output, "Terminal acceptance: PASS"));
    assert(!console_poll() && console_recovery_active());
  }
  reset_test();
  cmd_terminal("acceptance reset 0");
  step();
  uint64_t retired = owner.instance;
  console_terminal_service();
  assert(closure_calls == 1 && owner.state == TERMINAL_KERNEL &&
      acceptance.owned[0] != retired && !acceptance.stale_ok);
  closure_result = APP_TERM_DENIED_DONE;
  console_terminal_service();
  assert(acceptance.stale_ok);
  console_terminal_service();
  assert(!acceptance.active && strstr(output, "Terminal acceptance: PASS"));
  reset_test();
  cmd_terminal("acceptance exit 0");
  step();
  closure_result = APP_TERM_FAILED;
  console_terminal_service();
  assert(owner.state == TERMINAL_RECLAIM_PENDING);
  step();
  console_terminal_service();
  assert(strstr(output, "Terminal acceptance: FAIL"));
  reset_test();
  el0_context_start_application(1);
  cmd_terminal("acceptance exit 0");
  assert(starts == 1 && !acceptance.active && !resets);
  puts("Closure coordinator lifecycle/stale/peer/failure (simulated): PASS");
  reset_test();
  midi_progress.receiving = true;
  midi_progress.expected = 600;
  cmd_terminal("acceptance midi 0");
  step();
  closure_result = APP_TERM_INPUT_PENDING;
  console_terminal_service();
  feed("binary");
  closure_result = APP_TERM_DENIED_DONE;
  console_terminal_service();
  closure_phase = ACCEPTANCE_TERM_ACK;
  closure_result = APP_TERM_MORE;
  for (unsigned int i = 0; i < 120; i++) {
    now += 50000;
    midi_progress.received += 5;
    console_terminal_service();
  }
  closure_result = APP_TERM_EXITED;
  console_terminal_service();
  assert(!acceptance.failed && acceptance.rx_updates == 120);
  console_terminal_service();
  assert(strstr(output, "Terminal acceptance: PASS"));
  reset_test();
  midi_progress.receiving = true;
  midi_progress.expected = 600;
  cmd_terminal("acceptance midi 0");
  step();
  closure_result = APP_TERM_INPUT_PENDING;
  console_terminal_service();
  feed("binary");
  closure_result = APP_TERM_DENIED_DONE;
  console_terminal_service();
  midi_progress.received = 600; // A final total alone is not overlap proof.
  closure_result = APP_TERM_EXITED;
  console_terminal_service();
  assert(acceptance.failed);
  console_terminal_service();
  assert(strstr(output, "Terminal acceptance: FAIL"));
  puts("MIDI overlap requires paced progress and application polls: PASS");
  for (unsigned int late = 0; late < 3; late++) {
    reset_test();
    midi_progress.receiving = true;
    midi_progress.expected = 600;
    cmd_terminal("acceptance duplex 0");
    if (late == 1)
      midi_progress.generated = 599;
    step();
    closure_result = APP_TERM_INPUT_PENDING;
    console_terminal_service();
    feed("binary");
    closure_result = APP_TERM_DENIED_DONE;
    console_terminal_service();
    // Output completed while the host delayed binary input after grant.
    // Grant-to-completion totals alone must not establish active overlap.
    if (late == 2)
      midi_progress.generated = 600;
    closure_result = APP_TERM_MORE;
    closure_phase = ACCEPTANCE_TERM_ACK;
    for (unsigned int i = 0; i < 120; i++) {
      now += 50000;
      midi_progress.received += 5;
      if (!late)
        midi_progress.generated += 5;
      console_terminal_service();
    }
    midi_progress.generated = 600;
    midi_progress.generating = false;
    midi_progress.generated_complete = true;
    closure_result = APP_TERM_EXITED;
    console_terminal_service();
    assert(acceptance.failed == (bool)late);
    console_terminal_service();
    assert(strstr(output, late ? "Terminal acceptance: FAIL" :
        "Terminal acceptance: PASS"));
  }
  puts("Duplex requires output progress during active interval: PASS");
#endif
}

int main(void) {
  admission_tests();
  handover_tests();
  lifecycle_tests();
  editor_tests();
  diagnostic_tests();
  echo_regression();
  raw_coordinator_tests();
  closure_coordinator_tests();
  return 0;
}
