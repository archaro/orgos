#include "acceptance.h"
#include "syscall_abi.h"
#include "ipc_abi.h"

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

unsigned long acceptance_run(void) {
  const volatile unsigned long *constants = acceptance_constants;
  volatile unsigned long local = constants[0];
  unsigned long result = multiply(local);
  acceptance_control.initial = acceptance_initialised;
  acceptance_control.zero = acceptance_zero;
  acceptance_zero = acceptance_zero + result + acceptance_initialised;
  acceptance_initialised++;
  acceptance_control.result = acceptance_zero;
  if (acceptance_control.mode == ACCEPTANCE_EXIT ||
      acceptance_control.mode == ACCEPTANCE_EXIT_REJECT)
    terminate();
  if (acceptance_control.mode == ACCEPTANCE_EXECUTE)
    exercise();
  if (acceptance_control.mode)
    acceptance_fault(acceptance_control.mode, acceptance_control.target);
  return acceptance_zero;
}
