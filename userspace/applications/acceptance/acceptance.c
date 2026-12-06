#include "acceptance.h"
#include "syscall_abi.h"
#include "ipc_abi.h"
#include "console_abi.h"
#include <orgos/syscall.h>
#include <orgos/ipc.h>
#include <orgos/console.h>
#include <string.h>

const unsigned long acceptance_constants[] = {6, 7};
volatile unsigned long acceptance_initialised = 5;
volatile unsigned long acceptance_zero;
volatile struct acceptance_control acceptance_control;
extern struct acceptance_reply acceptance_call(unsigned long operation,
    unsigned long endpoint, unsigned long selector, unsigned long request,
    unsigned long length, unsigned long reply, unsigned long capacity);
extern void acceptance_finish(void) __attribute__((noreturn));
extern void acceptance_fault(unsigned long mode, unsigned long target)
    __attribute__((noreturn));
extern const unsigned char acceptance_entry[], __app_rodata_end[];

static void verify(unsigned long bit, int ok) {
  if (ok)
    acceptance_control.verified |= 1UL << bit;
  else
    acceptance_control.failures++;
}

// The volatile stack bytes stay live across every real trap and resumption.
__attribute__((noipa, noreturn)) static void exercise(void) {
  volatile unsigned char stack[32];
  for (unsigned long i = 0; i < sizeof(stack); i++)
    stack[i] = 0xa5;
  acceptance_control.stack = (unsigned long)stack;
  acceptance_control.phase = 1;
  struct acceptance_reply r = acceptance_call(SYSCALL_NOP, 0, 0, 0, 0, 0, 0);
  verify(8, r.status == SYSCALL_OK && r.length == 0 &&
      acceptance_initialised == 6 && acceptance_zero == 47 && stack[31] == 0xa5);
  acceptance_initialised++;
  acceptance_zero++;
  for (unsigned long n = 0; n < 8; n++) {
    unsigned long request = (unsigned long)acceptance_constants;
    unsigned long reply = (unsigned long)acceptance_control.buffer;
    unsigned long length = sizeof(acceptance_constants), capacity = length;
    if (n == 1) {
      request = (unsigned long)acceptance_control.buffer;
      reply = (unsigned long)stack;
    } else if (n == 2) {
      request = (unsigned long)acceptance_control.buffer;
      reply = request + 4; // Complete request must be staged before reply.
    } else if (n == 3) {
      reply = request;
    } else if (n == 4) {
      reply = (unsigned long)acceptance_entry;
    } else if (n == 5) {
      request = (unsigned long)acceptance_entry;
    } else if (n == 6) {
      request = (unsigned long)__app_rodata_end - 1;
      length = capacity = 2;
    } else if (n == 7) {
      length = 1;
      reply = acceptance_control.private_end - 1;
      capacity = 2; // Prospective one-byte echo fits; advertised capacity fails.
    }
    acceptance_control.phase = n + 2;
    r = acceptance_call(SYSCALL_IPC_CALL, IPC_ENDPOINT_ECHO, IPC_ECHO,
        request, length, reply, capacity);
    int ok = r.status == (n < 3 ? SYSCALL_OK : SYSCALL_EFAULT) &&
        r.length == (n < 3 ? sizeof(acceptance_constants) : 0);
    if (n < 3) {
      const volatile unsigned char *expected =
          (const volatile unsigned char *)acceptance_constants;
      const volatile unsigned char *observed = n == 1 ? stack :
          acceptance_control.buffer + (n == 2 ? 4 : 0);
      for (unsigned long i = 0; i < sizeof(acceptance_constants); i++)
        ok &= observed[i] == expected[i];
    }
    ok &= stack[31] == 0xa5 && acceptance_initialised == 7 &&
        acceptance_zero == 48;
    verify(n, ok);
  }
  acceptance_control.phase = ACCEPTANCE_COMPLETE;
  acceptance_finish(); // Known NOP completion site; verifier never resumes it.
}

// Ordinary nonvolatile reply storage deliberately exercises external-call
// memory effects. No raw acceptance bridge is used by this mode.
_Alignas(8) struct acceptance_wrapper_buffer acceptance_wrapper_buffer;

static int wrapper_buffer_ok(const struct acceptance_wrapper_buffer *buffer,
    unsigned char guard) {
  for (unsigned int i = 0; i < 8; i++)
    if (buffer->left[i] != guard || buffer->right[i] != guard)
      return 0;
  return memcmp(buffer->data, acceptance_constants, 16) == 0;
}

__attribute__((noipa, noreturn)) static void wrappers(void) {
  struct acceptance_wrapper_buffer stack;
  memset(&acceptance_wrapper_buffer, 0xa5, sizeof(acceptance_wrapper_buffer));
  memset(&stack, 0x5a, sizeof(stack));
  acceptance_control.stack = (unsigned long)&stack;
  acceptance_control.phase = 1;
  verify(0, orgos_nop() == SYSCALL_OK);
  acceptance_control.phase = 2;
  orgos_context_result_t context = orgos_get_context_id();
  acceptance_control.context_id = context.context_id;
  verify(1, context.status == SYSCALL_OK &&
      context.context_id == acceptance_control.target);
  acceptance_control.phase = 3;
  orgos_ipc_result_t r = orgos_ipc_call(IPC_ENDPOINT_ECHO, IPC_ECHO,
      acceptance_constants, 16, acceptance_wrapper_buffer.data, 16);
  verify(2, r.status == SYSCALL_OK && r.length == 16 &&
      wrapper_buffer_ok(&acceptance_wrapper_buffer, 0xa5));
  acceptance_control.phase = 4;
  r = orgos_ipc_call(IPC_ENDPOINT_ECHO, IPC_ECHO,
      acceptance_wrapper_buffer.data, 16, stack.data, 16);
  verify(3, r.status == SYSCALL_OK && r.length == 16 &&
      wrapper_buffer_ok(&stack, 0x5a));
  acceptance_control.phase = 5;
  r = orgos_ipc_call(IPC_ENDPOINT_ECHO, UINT64_MAX,
      acceptance_constants, 16, stack.data, 16);
  verify(4, r.status == SYSCALL_ENOSYS && !r.length &&
      wrapper_buffer_ok(&stack, 0x5a));
  acceptance_control.phase = 6;
  r = orgos_ipc_call(IPC_ENDPOINT_ECHO, IPC_ECHO,
      &stack, 0, acceptance_wrapper_buffer.data, 16);
  verify(5, r.status == SYSCALL_OK && !r.length &&
      wrapper_buffer_ok(&acceptance_wrapper_buffer, 0xa5));
  acceptance_control.phase = 7;
  r = orgos_ipc_call(IPC_ENDPOINT_ECHO, IPC_ECHO,
      &stack, 0, acceptance_wrapper_buffer.data, 0);
  verify(6, r.status == SYSCALL_OK && !r.length);
  acceptance_control.phase = 8;
  r = orgos_ipc_call(IPC_ENDPOINT_ECHO, IPC_ECHO,
      acceptance_constants, 16, stack.data, 0);
  verify(7, r.status == SYSCALL_ENOBUFS && !r.length &&
      wrapper_buffer_ok(&stack, 0x5a) &&
      wrapper_buffer_ok(&acceptance_wrapper_buffer, 0xa5));
  acceptance_control.phase = ACCEPTANCE_WRAPPER_CALLS;
  orgos_exit(acceptance_control.target ? 23 : -17);
}

// Volatile reads preserve real constant/data accesses at -O2. noipa keeps
// a genuine call and prevents interprocedural replacement of the body.
__attribute__((noipa)) static unsigned long multiply(unsigned long value) {
  volatile unsigned long local = value;
  const volatile unsigned long *constants = acceptance_constants;
  return local * constants[1];
}

// Private diagnostic mode only: target contains the full raw status bits.
// No reusable termination or startup interface is supplied here.
__attribute__((noipa, noreturn)) static void terminate(void) {
  acceptance_control.phase = 1;
  if (acceptance_control.mode == ACCEPTANCE_EXIT_REJECT) {
    struct acceptance_reply r = acceptance_call(SYSCALL_EXIT,
        0x00000000ffffffffUL, 0, 0, 0, 0, 0);
    verify(0, r.status == SYSCALL_EINVAL && r.length == 0);
  }
  acceptance_control.phase = 2;
  acceptance_call(SYSCALL_EXIT, acceptance_control.target, 0, 0, 0, 0, 0);
  // Identifiable unexpected-return evidence; neither NOP nor BRK is exit.
  acceptance_control.phase = ACCEPTANCE_EXIT_RETURNED;
  acceptance_control.failures++;
  acceptance_finish();
}

// Raw acceptance-only calls, not a reusable console API. Every retry traps
// and returns to the foreground coordinator, including zero progress.
__attribute__((noipa, noreturn)) static void console_exchange(void) {
  static const unsigned char marker[] = ACCEPTANCE_CONSOLE_MARKER;
  static const unsigned char expected[] = "uart";
  unsigned char reply[8];
  struct acceptance_reply r = acceptance_call(SYSCALL_NOP, 0, 0, 0, 0, 0, 0);
  verify(2, r.status == SYSCALL_OK && !r.length);
  unsigned long sent = 0, received = 0;
  while (sent < sizeof(marker) - 1 && !acceptance_control.failures) {
    memset(reply, 0xa5, sizeof(reply));
    acceptance_control.phase = 1;
    r = acceptance_call(SYSCALL_IPC_CALL, IPC_ENDPOINT_CONSOLE,
        IPC_CONSOLE_WRITE, (unsigned long)(marker + sent),
        sizeof(marker) - 1 - sent, (unsigned long)(reply + 1), 6);
    unsigned long count = (unsigned long)reply[1] |
        ((unsigned long)reply[2] << 8) | ((unsigned long)reply[3] << 16) |
        ((unsigned long)reply[4] << 24);
    if (r.status || r.length != 4 || count > sizeof(marker) - 1 - sent ||
        reply[0] != 0xa5 || reply[5] != 0xa5 || reply[6] != 0xa5 ||
        reply[7] != 0xa5) {
      acceptance_control.failures++;
      break;
    }
    sent += count;
    acceptance_control.result = sent;
  }
  verify(0, sent == sizeof(marker) - 1);
  while (received < ACCEPTANCE_CONSOLE_INPUT_SIZE &&
      !acceptance_control.failures) {
    memset(reply, 0x5a, sizeof(reply));
    acceptance_control.phase = 2;
    r = acceptance_call(SYSCALL_IPC_CALL, IPC_ENDPOINT_CONSOLE,
        IPC_CONSOLE_READ, 0, 0, (unsigned long)(reply + 1),
        ACCEPTANCE_CONSOLE_INPUT_SIZE - received);
    if (r.status || r.length > ACCEPTANCE_CONSOLE_INPUT_SIZE - received ||
        reply[0] != 0x5a) {
      acceptance_control.failures++;
      break;
    }
    for (unsigned long i = r.length + 1; i < sizeof(reply); i++)
      if (reply[i] != 0x5a)
        acceptance_control.failures++;
    for (unsigned long i = 0; i < r.length; i++) {
      unsigned char byte = reply[i + 1];
      acceptance_control.buffer[received] = byte;
      if (byte != expected[received])
        acceptance_control.failures++;
      received++;
    }
    acceptance_control.context_id = received;
  }
  verify(1, received == ACCEPTANCE_CONSOLE_INPUT_SIZE);
  acceptance_control.phase = 3;
  acceptance_finish(); // Final NOP; coordinator must not resume the BRK.
}

// Ordinary nonvolatile storage is observed after each public external call.
__attribute__((noipa, noreturn)) static void console_api_exchange(void) {
  static const unsigned char marker[] = ACCEPTANCE_CONSOLE_API_MARKER;
  static const unsigned char expected[] = ACCEPTANCE_CONSOLE_API_INPUT;
  unsigned char input[8];
  orgos_console_result_t r;
  verify(2, orgos_nop() == SYSCALL_OK);
  memset(input, 0x5a, sizeof(input));
  acceptance_control.phase = 4;
  r = orgos_console_read(input + 1, 0);
  verify(3, r.status == SYSCALL_OK && r.count == 0);
  acceptance_control.phase = 5;
  r = orgos_console_write(marker, 0);
  verify(4, r.status == SYSCALL_OK && r.count == 0);
  acceptance_control.phase = 6;
  r = orgos_console_read(input + 1, (1UL << 32) | 1);
  verify(5, r.status == SYSCALL_EMSGSIZE && r.count == 0);
  acceptance_control.phase = 7;
  r = orgos_console_write(marker, (1UL << 32) | 1);
  verify(6, r.status == SYSCALL_EMSGSIZE && r.count == 0);
  acceptance_control.phase = 8;
  r = orgos_console_read((void *)acceptance_entry, 1);
  verify(7, r.status == SYSCALL_EFAULT && r.count == 0);
  acceptance_control.phase = 9;
  r = orgos_console_write(NULL, 1);
  verify(8, r.status == SYSCALL_EFAULT && r.count == 0);
  for (unsigned int i = 0; i < sizeof(input); i++)
    if (input[i] != 0x5a)
      acceptance_control.failures++;
  size_t sent = 0, received = 0;
  while (sent < sizeof(marker) - 1 && !acceptance_control.failures) {
    acceptance_control.phase = 1;
    r = orgos_console_write(marker + sent, sizeof(marker) - 1 - sent);
    if (r.status != SYSCALL_OK || r.count > sizeof(marker) - 1 - sent) {
      acceptance_control.failures++;
      break;
    }
    sent += r.count;
    acceptance_control.result = sent;
  }
  verify(0, sent == sizeof(marker) - 1);
  while (received < ACCEPTANCE_CONSOLE_INPUT_SIZE &&
      !acceptance_control.failures) {
    memset(input, 0x5a, sizeof(input));
    acceptance_control.phase = 2;
    r = orgos_console_read(input + 1,
        ACCEPTANCE_CONSOLE_INPUT_SIZE - received);
    if (r.status != SYSCALL_OK ||
        r.count > ACCEPTANCE_CONSOLE_INPUT_SIZE - received ||
        input[0] != 0x5a) {
      acceptance_control.failures++;
      break;
    }
    for (size_t i = r.count + 1; i < sizeof(input); i++)
      if (input[i] != 0x5a)
        acceptance_control.failures++;
    for (size_t i = 0; i < r.count; i++) {
      unsigned char byte = input[i + 1];
      acceptance_control.buffer[received] = byte;
      if (byte != expected[received])
        acceptance_control.failures++;
      received++;
    }
    acceptance_control.context_id = received;
  }
  verify(1, received == ACCEPTANCE_CONSOLE_INPUT_SIZE);
  acceptance_control.phase = 3;
  acceptance_finish(); // Same final NOP suspension, never normal EXIT.
}

// Private acceptance loops trap on every attempt; no runtime I/O helpers.
static void terminal_send(const unsigned char *bytes, size_t length,
    unsigned long phase) {
  size_t sent = 0;
  while (sent < length && !acceptance_control.failures) {
    acceptance_control.phase = phase;
    orgos_console_result_t r = orgos_console_write(bytes + sent,
        length - sent);
    if (r.status || r.count > length - sent) {
      acceptance_control.failures++;
      break;
    }
    sent += r.count;
  }
}

static void terminal_receive(const unsigned char *expected, size_t length,
    unsigned long phase) {
  size_t received = 0;
  while (received < length && !acceptance_control.failures) {
    unsigned char bytes[12];
    memset(bytes, 0xa5, sizeof(bytes));
    acceptance_control.phase = phase;
    orgos_console_result_t r = orgos_console_read(bytes + 1,
        length - received);
    if (r.status || r.count > length - received || bytes[0] != 0xa5) {
      acceptance_control.failures++;
      break;
    }
    for (size_t i = r.count + 1; i < sizeof(bytes); i++)
      if (bytes[i] != 0xa5)
        acceptance_control.failures++;
    for (size_t i = 0; i < r.count; i++) {
      if (bytes[i + 1] != expected[received])
        acceptance_control.failures++;
      size_t base = phase == ACCEPTANCE_TERM_ACK ? 16 : 0;
      acceptance_control.buffer[base + received++] = bytes[i + 1];
    }
    acceptance_control.context_id = received;
  }
}

__attribute__((noipa, noreturn)) static void terminal_acceptance(void) {
  static const unsigned char payload[] = {ACCEPTANCE_TERMINAL_BYTES};
  static const unsigned char frame[] = ACCEPTANCE_TERMINAL_PREFIX
      "\x41\x00\x0d\x0a\x7f\x80\xff\x1b" ACCEPTANCE_TERMINAL_SUFFIX;
  static const unsigned char marker[] = ACCEPTANCE_TERMINAL_READY;
  terminal_send(marker, sizeof(marker) - 1, ACCEPTANCE_TERM_MARKER);
  verify(0, !acceptance_control.failures);
  terminal_receive(payload, sizeof(payload), ACCEPTANCE_TERM_INPUT);
  verify(1, !acceptance_control.failures);
  terminal_send(frame, sizeof(frame) - 1, ACCEPTANCE_TERM_OUTPUT);
  verify(2, !acceptance_control.failures);
  if (acceptance_control.mode == ACCEPTANCE_TERMINAL_MIDI) {
    static const unsigned char ack[] = "done";
    terminal_receive(ack, sizeof(ack) - 1, ACCEPTANCE_TERM_ACK);
    verify(3, !acceptance_control.failures);
  }
  acceptance_control.phase = ACCEPTANCE_TERM_VERIFIED;
  orgos_nop(); // Trusted self-verification checkpoint before backing retires.
  if (acceptance_control.mode == ACCEPTANCE_TERMINAL_FAULT)
    acceptance_fault(ACCEPTANCE_STORE_TEXT, (unsigned long)acceptance_entry);
  acceptance_control.phase = ACCEPTANCE_TERM_EXIT_CALL;
  orgos_exit(ACCEPTANCE_TERMINAL_STATUS);
}

__attribute__((noipa, noreturn)) static void terminal_denied(void) {
  static const unsigned char forbidden[] = "PEER-MUST-NOT-APPEAR";
  unsigned char bytes[12];
  for (unsigned long n = 0; n < 6; n++) {
    memset(bytes, 0x5a, sizeof(bytes));
    acceptance_control.phase = ACCEPTANCE_TERM_DENIED_FIRST + n;
    orgos_console_result_t r = {0, 0};
    if (n == 0)
      r = orgos_console_read(bytes + 1, 8);
    else if (n == 1)
      r = orgos_console_write(forbidden, sizeof(forbidden) - 1);
    else if (n == 2)
      r = orgos_console_read(bytes + 1, 0);
    else if (n == 3)
      r = orgos_console_write(forbidden, 0);
    else if (n == 4)
      r = orgos_console_read((void *)acceptance_entry, 1);
    else
      r.status = orgos_nop();
    int ok = r.status == (n < 4 ? SYSCALL_EACCES :
        n == 4 ? SYSCALL_EFAULT : SYSCALL_OK) && !r.count;
    for (size_t i = 0; i < sizeof(bytes); i++)
      ok &= bytes[i] == 0x5a;
    verify(n, ok);
  }
  acceptance_control.phase = ACCEPTANCE_TERM_DENIED_DONE;
  acceptance_finish(); // Never resume its BRK.
}

unsigned long acceptance_run(void) {
  const volatile unsigned long *constants = acceptance_constants;
  volatile unsigned long local = constants[0];
  unsigned long result = multiply(local);
  acceptance_control.initial = acceptance_initialised;
  acceptance_control.zero = acceptance_zero;
  acceptance_zero = acceptance_zero + result + acceptance_initialised;
  acceptance_initialised++;
  acceptance_control.result = acceptance_zero;
  if (acceptance_control.mode >= ACCEPTANCE_TERMINAL_EXIT &&
      acceptance_control.mode <= ACCEPTANCE_TERMINAL_MIDI)
    terminal_acceptance();
  if (acceptance_control.mode == ACCEPTANCE_TERMINAL_DENIED)
    terminal_denied();
  if (acceptance_control.mode == ACCEPTANCE_CONSOLE_API) {
    acceptance_control.result = 0;
    console_api_exchange();
  }
  if (acceptance_control.mode == ACCEPTANCE_CONSOLE) {
    acceptance_control.result = 0;
    console_exchange();
  }
  if (acceptance_control.mode == ACCEPTANCE_WRAPPERS)
    wrappers();
  if (acceptance_control.mode == ACCEPTANCE_EXIT ||
      acceptance_control.mode == ACCEPTANCE_EXIT_REJECT)
    terminate();
  if (acceptance_control.mode == ACCEPTANCE_EXECUTE)
    exercise();
  if (acceptance_control.mode)
    acceptance_fault(acceptance_control.mode, acceptance_control.target);
  return acceptance_zero;
}
