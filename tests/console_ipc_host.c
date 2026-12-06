// SPDX-License-Identifier: MIT
// Reuse the focused ownership fixtures, not a second lifecycle framework.
#define main ownership_tests_main
#include "terminal_host.c"
#undef main
#include <stdlib.h>
#include "../src/ipc_console.c"
#include "../src/ipc_endpoints.c"
#include "../src/user_memory.c"
#include "../src/ipc.c"
#include <setjmp.h>
#include "../userspace/applications/acceptance/acceptance.c"

static unsigned char data_pages[2][4096], stacks[2][4096];
static const unsigned char constants[] =
    {0, 0x7f, 0x80, 0xff, 0x1b, '\r', '\n'};
const application_image_t application_image = {
  .text = {.start = EL0_APP_TEXT_VA, .end = EL0_APP_TEXT_VA + 4},
  .constants = {.start = EL0_APP_RODATA_VA,
    .end = EL0_APP_RODATA_VA + sizeof(constants), .backing = constants},
  .writable = {.start = EL0_APP_DATA_VA, .end = EL0_APP_DATA_TOP}
};
void *application_data_backing(unsigned int id) { return data_pages[id]; }
void *el0_stack_backing(unsigned int id) { return stacks[id]; }
_Noreturn void exception_panic(uint64_t a, uint64_t b, uint64_t c,
    uint64_t d, uint64_t e) {
  (void)a; (void)b; (void)c; (void)d; (void)e;
  abort();
}

static uint8_t tx[512];
static unsigned int tx_count, tx_attempts, tx_limit;
static void owner_claim(void);
bool uart_try_putc(uint8_t value) {
  tx_attempts++;
  if (tx_count == tx_limit)
    return false;
  assert(tx_count < sizeof(tx));
  tx[tx_count++] = value;
  return true;
}

// Run the actual raw C workload with a synchronous native call substitute.
// This tests its retry/guard logic, not real traps or EL0 resumption.
static jmp_buf application_done;
static unsigned int application_calls, application_reads;
static bool api_run;
static int terminal_stop, terminal_exit_status;
static bool bad_binary_input;
struct acceptance_reply acceptance_call(unsigned long op,
    unsigned long endpoint, unsigned long selector, unsigned long request,
    unsigned long length, unsigned long reply, unsigned long capacity) {
  assert(++application_calls < 128);
  if (op == SYSCALL_NOP)
    return (struct acceptance_reply){0, 0};
  assert(op == SYSCALL_IPC_CALL && endpoint == IPC_ENDPOINT_CONSOLE);
  tx_limit = tx_count + (application_calls % 2 ? 0 : 2);
  if (selector == IPC_CONSOLE_READ && ++application_reads % 2 == 0) {
    unsigned int index = input_head;
    assert(index < 4);
    input[input_head++] = (unsigned char)"uart"[index];
  }
  ipc_result_t r = ipc_console(0, selector, (const unsigned char *)request,
      length, (unsigned char *)reply, capacity);
  return (struct acceptance_reply){r.status, r.length};
}
_Noreturn void acceptance_finish(void) { longjmp(application_done, 1); }
_Noreturn void acceptance_fault(unsigned long mode, unsigned long target) {
  assert(acceptance_control.mode == ACCEPTANCE_TERMINAL_FAULT &&
      mode == ACCEPTANCE_STORE_TEXT &&
      target == (unsigned long)acceptance_entry);
  terminal_stop = 3;
  longjmp(application_done, 1); // Native stand-in, not a protection fault.
}
const unsigned char acceptance_entry[4] = {0}, __app_rodata_end[1] = {0};
orgos_status_t orgos_nop(void) { assert(api_run); return SYSCALL_OK; }
orgos_context_result_t orgos_get_context_id(void) { abort(); }
orgos_ipc_result_t orgos_ipc_call(uint64_t endpoint, uint64_t op,
    const void *request, size_t length, void *reply, size_t capacity) {
  assert(api_run && ++application_calls < 128);
  assert(endpoint == IPC_ENDPOINT_CONSOLE);
  if (length > IPC_MAX_REQUEST || capacity > IPC_MAX_REPLY)
    return (orgos_ipc_result_t){SYSCALL_EMSGSIZE, 0};
  if ((op == IPC_CONSOLE_READ && reply == acceptance_entry && capacity) ||
      (op == IPC_CONSOLE_WRITE && !request && length))
    return (orgos_ipc_result_t){SYSCALL_EFAULT, 0};
  tx_limit = tx_count + (application_calls % 2 ? 0 : 2);
  if (op == IPC_CONSOLE_READ && capacity &&
      acceptance_control.mode != ACCEPTANCE_TERMINAL_DENIED &&
      ++application_reads % 2 == 0) {
    unsigned int index = input_head;
    if (acceptance_control.mode >= ACCEPTANCE_TERMINAL_EXIT) {
      static const unsigned char bytes[] = {ACCEPTANCE_TERMINAL_BYTES};
      assert(index < 12);
      input[input_head++] = index < 8 ? bytes[index] :
          (unsigned char)"done"[index - 8];
      if (bad_binary_input && index == 0)
        input[input_head - 1] ^= 1;
    } else {
      assert(index < 4);
      input[input_head++] = (unsigned char)ACCEPTANCE_CONSOLE_API_INPUT[index];
    }
  }
  ipc_result_t r = ipc_console(0, op, request, length, reply, capacity);
  return (orgos_ipc_result_t){r.status, r.length};
}
_Noreturn void orgos_exit(int status) {
  terminal_exit_status = status;
  terminal_stop = 2;
  longjmp(application_done, 1);
}

static void application_test(void) {
  owner_claim();
  api_run = false;
  application_calls = application_reads = 0;
  memset((void *)&acceptance_control, 0, sizeof(acceptance_control));
  if (!setjmp(application_done))
    console_exchange();
  assert(acceptance_control.phase == 3 && !acceptance_control.failures &&
      acceptance_control.verified == 7 && acceptance_control.context_id == 4);
  assert(tx_count == sizeof(ACCEPTANCE_CONSOLE_MARKER) - 1);
  assert(!memcmp(tx, ACCEPTANCE_CONSOLE_MARKER, tx_count));
  assert(application_reads == 8); // Four empty polls, four individual bytes.
  puts("Raw C application partial/zero progress and guards (native): PASS");
  owner_claim();
  api_run = true;
  application_calls = application_reads = 0;
  memset((void *)&acceptance_control, 0, sizeof(acceptance_control));
  if (!setjmp(application_done))
    console_api_exchange();
  assert(acceptance_control.phase == 3 && !acceptance_control.failures &&
      acceptance_control.verified == 0x1ff &&
      acceptance_control.context_id == 4);
  assert(tx_count == sizeof(ACCEPTANCE_CONSOLE_API_MARKER) - 1);
  assert(!memcmp(tx, ACCEPTANCE_CONSOLE_API_MARKER, tx_count));
  assert(application_reads == 8);
  assert(!memcmp((const void *)acceptance_control.buffer,
      ACCEPTANCE_CONSOLE_API_INPUT, 4));
  puts("API C application public wrappers/errors/fragmented input: PASS");
}

static void owner_claim(void) {
  reset_test();
  granted(0);
  slots[0].state = EL0_CONTEXT_SYSCALL;
  claim_id = 0;
  servicing = &slots[0];
  tx_count = tx_attempts = 0;
  tx_limit = 512;
}

static void closure_application_tests(void) {
  // Native longjmp control only; application I/O buffers remain ordinary C.
  for (volatile unsigned int mode = ACCEPTANCE_TERMINAL_EXIT;
       mode <= ACCEPTANCE_TERMINAL_MIDI; mode++) {
    owner_claim();
    api_run = true;
    terminal_stop = application_calls = application_reads = 0;
    memset((void *)&acceptance_control, 0, sizeof(acceptance_control));
    acceptance_control.mode = mode;
    if (!setjmp(application_done))
      terminal_acceptance();
    assert(!acceptance_control.failures);
    assert(acceptance_control.verified ==
        (acceptance_control.mode == ACCEPTANCE_TERMINAL_MIDI ? 15U : 7U));
    assert(terminal_stop ==
        (acceptance_control.mode == ACCEPTANCE_TERMINAL_FAULT ? 3 : 2));
    if (terminal_stop == 2)
      assert(terminal_exit_status == ACCEPTANCE_TERMINAL_STATUS);
    const unsigned char payload[] = {ACCEPTANCE_TERMINAL_BYTES};
    size_t marker = sizeof(ACCEPTANCE_TERMINAL_READY) - 1;
    size_t prefix = sizeof(ACCEPTANCE_TERMINAL_PREFIX) - 1;
    size_t suffix = sizeof(ACCEPTANCE_TERMINAL_SUFFIX) - 1;
    assert(tx_count == marker + prefix + sizeof(payload) + suffix);
    assert(!memcmp(tx, ACCEPTANCE_TERMINAL_READY, marker));
    assert(!memcmp(tx + marker, ACCEPTANCE_TERMINAL_PREFIX, prefix));
    assert(!memcmp(tx + marker + prefix, payload, sizeof(payload)));
    assert(!memcmp(tx + marker + prefix + sizeof(payload),
        ACCEPTANCE_TERMINAL_SUFFIX, suffix));
  }
  reset_test();
  owner_claim();
  api_run = bad_binary_input = true;
  application_calls = application_reads = terminal_stop = 0;
  memset((void *)&acceptance_control, 0, sizeof(acceptance_control));
  acceptance_control.mode = ACCEPTANCE_TERMINAL_EXIT;
  if (!setjmp(application_done))
    terminal_acceptance();
  assert(acceptance_control.failures && acceptance_control.verified != 7);
  assert(tx_count == sizeof(ACCEPTANCE_TERMINAL_READY) - 1);
  bad_binary_input = false;
  reset_test();
  granted(1);
  el0_context_start_application(0);
  slots[0].state = EL0_CONTEXT_SYSCALL;
  servicing = &slots[0]; claim_id = 0;
  tx_count = tx_attempts = application_calls = application_reads = 0;
  api_run = true;
  memset((void *)&acceptance_control, 0, sizeof(acceptance_control));
  acceptance_control.mode = ACCEPTANCE_TERMINAL_DENIED;
  feed("owner input");
  if (!setjmp(application_done))
    terminal_denied();
  assert(!acceptance_control.failures && acceptance_control.verified == 0x3f);
  assert(!input_tail && !tx_attempts && owner.context_id == 1);
  puts("Closure C binary/denial/terminal paths (native substitutes): PASS");
}

static unsigned int accepted(const unsigned char *bytes) {
  return (unsigned int)bytes[0] | ((unsigned int)bytes[1] << 8) |
      ((unsigned int)bytes[2] << 16) | ((unsigned int)bytes[3] << 24);
}

static void read_tests(void) {
  unsigned char reply[256];
  owner_claim();
  ipc_result_t r = ipc_console(0, IPC_CONSOLE_READ, NULL, 0, reply, 256);
  assert(!r.status && !r.length && reads == 1);
  for (unsigned int amount = 1; amount <= 256; amount++) {
    owner_claim();
    for (unsigned int i = 0; i < amount; i++)
      input[input_head++] = (uint8_t)i;
    memset(reply, 0xa5, sizeof(reply));
    unsigned int capacity = amount == 256 ? 256 : amount + 1;
    r = ipc_console(0, IPC_CONSOLE_READ, NULL, 0, reply, capacity);
    assert(!r.status && r.length == amount);
    assert(reads == amount + (amount < capacity));
    for (unsigned int i = 0; i < amount; i++)
      assert(reply[i] == (uint8_t)i);
    if (amount < 256)
      assert(reply[amount] == 0xa5);
  }
  owner_claim();
  feed("abcdef");
  r = ipc_console(0, IPC_CONSOLE_READ, NULL, 0, reply, 3);
  assert(r.length == 3 && reads == 3 && input_head - input_tail == 3);
  r = ipc_console(0, IPC_CONSOLE_READ, NULL, 0, reply + 3, 3);
  assert(r.length == 3 && reads == 6 && !memcmp(reply, "abcdef", 6));
  feed("still queued");
  unsigned int tail = input_tail;
  r = ipc_console(0, IPC_CONSOLE_READ, NULL, 0, reply, 0);
  assert(!r.status && !r.length && reads == 6 && input_tail == tail);
  owner_claim();
  feed("a");
  receive_inject_at = 2;
  r = ipc_console(0, IPC_CONSOLE_READ, NULL, 0, reply, 3);
  assert(r.length == 2 && reply[0] == 'a' && reply[1] == 0xe7 && reads == 3);
  puts("Console READ bounds/raw order/concurrent arrival: PASS");
}

static void write_tests(void) {
  unsigned char request[256], reply[16];
  for (unsigned int i = 0; i < sizeof(request); i++)
    request[i] = (unsigned char)i;
  for (unsigned int limit = 0; limit <= 256; limit++) {
    owner_claim();
    tx_limit = limit;
    memset(reply, 0xa5, sizeof(reply));
    ipc_result_t r = ipc_console(0, IPC_CONSOLE_WRITE, request, 256,
        reply, sizeof(reply));
    assert(!r.status && r.length == 4 && accepted(reply) == limit);
    assert(tx_count == limit && tx_attempts == limit + (limit < 256));
    assert(!memcmp(tx, request, limit));
    for (unsigned int i = 4; i < sizeof(reply); i++)
      assert(reply[i] == 0xa5);
    // Retry the suffix, never duplicate an already accepted byte.
    tx_limit = 256;
    r = ipc_console(0, IPC_CONSOLE_WRITE, request + limit, 256 - limit,
        reply, 4);
    assert(!r.status && r.length == 4 && accepted(reply) == 256 - limit);
    assert(tx_count == 256 && !memcmp(tx, request, 256));
  }
  owner_claim();
  ipc_result_t r = ipc_console(0, IPC_CONSOLE_WRITE, NULL, 0, reply, 4);
  assert(!r.status && r.length == 4 && !accepted(reply) && !tx_attempts);
  puts("Console WRITE every prefix/count encoding/suffix retry: PASS");
}

static void reject(unsigned int caller, uint64_t op, size_t length,
    size_t capacity, int64_t status) {
  unsigned char reply[256], request[1] = {0x80};
  memset(reply, 0xa5, sizeof(reply));
  unsigned int before_reads = reads, before_tx = tx_attempts;
  unsigned int tail = input_tail, discarded_before = discarded;
  terminal_info_t before = terminal_get_info();
  ipc_result_t r = ipc_console(caller, op, request, length, reply, capacity);
  assert(r.status == status && !r.length && reads == before_reads &&
      tx_attempts == before_tx && input_tail == tail &&
      discarded == discarded_before);
  terminal_info_t after = terminal_get_info();
  assert(before.state == after.state && before.instance == after.instance &&
      before.transitions == after.transitions);
  for (unsigned int i = 0; i < sizeof(reply); i++)
    assert(reply[i] == 0xa5);
}

static void authorization_tests(void) {
  owner_claim();
  reject(0, IPC_CONSOLE_READ, 1, 16, SYSCALL_EINVAL);
  reject(0, IPC_CONSOLE_WRITE, 1, 3, SYSCALL_ENOBUFS);
  reject(0, IPC_CONSOLE_WRITE, 0, 0, SYSCALL_ENOBUFS);
  reject(0, 2, 0, 16, SYSCALL_ENOSYS);
  reject(0, UINT64_C(1) << 32, 0, 16, SYSCALL_ENOSYS);
  reject(0, (UINT64_C(1) << 32) | 1, 0, 16, SYSCALL_ENOSYS);
  reject(1, UINT64_MAX, 1, 0, SYSCALL_EACCES);
  slots[0].instance++;
  reject(0, 0, 0, 16, SYSCALL_EACCES);
  slots[0].instance--;
  servicing = NULL;
  reject(0, 0, 0, 16, SYSCALL_EACCES);
  servicing = &slots[1]; claim_id = 1;
  reject(0, 0, 0, 16, SYSCALL_EACCES);
  owner_claim();
  terminal_revoke();
  reject(0, 0, 0, 16, SYSCALL_EACCES);
  owner_claim(); owner.state = TERMINAL_GRANT_PENDING;
  reject(0, 0, 0, 16, SYSCALL_EACCES);
  owner_claim(); owner.state = TERMINAL_KERNEL;
  reject(0, 0, 0, 16, SYSCALL_EACCES);
  puts("Console rejection/authorization/zero side effects: PASS");
}

static void transport(uint64_t *args, int64_t status, unsigned int length,
    unsigned int calls) {
  memset(data_pages, 0xa5, sizeof(data_pages));
  memset(stacks, 0x5a, sizeof(stacks));
  unsigned int before_reads = reads, before_tx = tx_attempts;
  ipc_outcome_t outcome;
  assert(ipc_transfer(0, args, ipc_endpoints, ipc_endpoint_count, &outcome));
  assert(outcome.invariant == IPC_INVARIANT_NONE &&
      outcome.result.status == status && outcome.result.length == length &&
      outcome.invocations == calls);
  if (status)
    assert(reads == before_reads && tx_attempts == before_tx);
  for (unsigned int i = 0; i < sizeof(data_pages[0]); i++) {
    unsigned char expected = 0xa5;
    if (!status && i >= 16 && i < 16 + length) {
      if (args[0] == IPC_ENDPOINT_ECHO)
        expected = constants[i - 16];
      else if (args[1] == IPC_CONSOLE_READ)
        expected = (unsigned char)"raw"[i - 16];
      else
        expected = i == 16 ? (unsigned char)tx_count : 0;
    }
    assert(data_pages[0][i] == expected && data_pages[1][i] == 0xa5);
    assert(stacks[0][i] == 0x5a && stacks[1][i] == 0x5a);
  }
}

static void transport_tests(void) {
  owner_claim();
  uint64_t args[6] = {2, 0, 0, 0, EL0_APP_DATA_VA + 16, 16};
  feed("raw");
  transport(args, SYSCALL_OK, 3, 1);
  args[1] = 1; args[2] = EL0_APP_RODATA_VA; args[3] = sizeof(constants);
  transport(args, SYSCALL_OK, 4, 1);
  args[5] = 3;
  transport(args, SYSCALL_ENOBUFS, 0, 1);
  args[1] = 0; args[5] = 16;
  transport(args, SYSCALL_EINVAL, 0, 1);
  args[3] = UINT64_C(1) << 32;
  transport(args, SYSCALL_EMSGSIZE, 0, 0);
  args[3] = 0;
  transport(args, SYSCALL_EINVAL, 0, 0);
  args[2] = 0; args[5] = UINT64_MAX;
  transport(args, SYSCALL_EMSGSIZE, 0, 0);
  args[5] = 16; args[0] = (UINT64_C(1) << 32) | 2;
  transport(args, SYSCALL_ENOENT, 0, 0);
  args[0] = 2; args[1] = 1; args[4] = EL0_APP_DATA_TOP - 4; args[5] = 8;
  transport(args, SYSCALL_EFAULT, 0, 0);
  owner.instance++; // Valid transport claim, stale resource authority.
  transport(args, SYSCALL_EFAULT, 0, 0);
  args[4] = EL0_APP_DATA_VA + 16; args[5] = 3; args[1] = UINT64_MAX;
  transport(args, SYSCALL_EACCES, 0, 1);
  args[2] = EL0_APP_TEXT_VA; args[3] = 1;
  transport(args, SYSCALL_EFAULT, 0, 0);
  args[0] = IPC_ENDPOINT_ECHO; args[1] = IPC_ECHO;
  args[2] = EL0_APP_RODATA_VA; args[3] = sizeof(constants); args[5] = 16;
  transport(args, SYSCALL_OK, sizeof(constants), 1);
  puts("Production table/transport/copies/precedence/peer guards: PASS");
}

int main(void) {
  read_tests();
  write_tests();
  authorization_tests();
  transport_tests();
  application_test();
  closure_application_tests();
  return 0;
}
