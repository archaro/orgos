// Native execution of the actual C workload with a synchronous mock bridge.
// No AArch64 instruction execution, MMU, fault or trap ownership is implied.
#include <assert.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../userspace/applications/acceptance/acceptance.c"

const unsigned char acceptance_entry[4];
__asm__(".global __app_rodata_end\n"
        ".set __app_rodata_end, acceptance_constants+16\n");
static jmp_buf finished;
static unsigned int calls, dispatches;
static int corrupt;
static int exit_return;

static int inside(unsigned long address, unsigned long length,
    unsigned long start, unsigned long capacity) {
  return address >= start && address - start < capacity &&
      length <= capacity - (address - start);
}

struct acceptance_reply acceptance_call(unsigned long operation,
    unsigned long endpoint, unsigned long selector, unsigned long request,
    unsigned long length, unsigned long reply, unsigned long capacity) {
  calls++;
  if (acceptance_control.mode == ACCEPTANCE_EXIT ||
      acceptance_control.mode == ACCEPTANCE_EXIT_REJECT) {
    assert(operation == SYSCALL_EXIT && !selector && !request &&
           !length && !reply && !capacity);
    if (acceptance_control.phase == 1) {
      assert(endpoint == 0xffffffffUL);
      return (struct acceptance_reply){SYSCALL_EINVAL, 0};
    }
    assert(acceptance_control.phase == 2 &&
           endpoint == acceptance_control.target);
    if (exit_return)
      return (struct acceptance_reply){0};
    longjmp(finished, 2); // Mock successful termination, no C return.
  }
  assert(acceptance_control.phase == calls);
  if (calls == 1) {
    assert(operation == SYSCALL_NOP && !endpoint && !selector && !request &&
           !length && !reply && !capacity);
    return (struct acceptance_reply){0};
  }
  assert(operation == SYSCALL_IPC_CALL && endpoint == IPC_ENDPOINT_ECHO &&
         selector == IPC_ECHO);
  unsigned long buffer = (unsigned long)acceptance_control.buffer;
  int readable = inside(request, length, (unsigned long)acceptance_constants, 16)
      || inside(request, length, buffer, 64);
  int writable = inside(reply, capacity, buffer, 64) ||
      inside(reply, capacity, acceptance_control.stack, 32);
  if (!readable || !writable)
    return (struct acceptance_reply){SYSCALL_EFAULT, 0};
  unsigned char staged[16];
  assert(length <= sizeof(staged) && length <= capacity);
  memcpy(staged, (const void *)request, length);
  if (corrupt && calls == 2)
    staged[0] ^= 1;
  memcpy((void *)reply, staged, length);
  dispatches++;
  return (struct acceptance_reply){SYSCALL_OK, length};
}

void acceptance_finish(void) { longjmp(finished, 1); }
void acceptance_fault(unsigned long mode, unsigned long target) {
  (void)mode; (void)target;
  assert(0 && "native fixture must never execute hardware-negative modes");
  __builtin_unreachable();
}

static void run(int inject) {
  memset((void *)&acceptance_control, 0, sizeof(acceptance_control));
  acceptance_initialised = 5; acceptance_zero = 0;
  acceptance_control.mode = ACCEPTANCE_EXECUTE;
  acceptance_control.private_end = (unsigned long)&acceptance_control +
      sizeof(acceptance_control) + 16;
  calls = dispatches = 0; corrupt = inject;
  if (!setjmp(finished))
    acceptance_run();
  assert(calls == 9 && dispatches == 3);
  assert(acceptance_control.phase == ACCEPTANCE_COMPLETE);
  assert(acceptance_control.initial == 5 && !acceptance_control.zero &&
         acceptance_control.result == 47);
  assert(acceptance_initialised == 7 && acceptance_zero == 48);
  if (inject)
    assert(acceptance_control.failures && acceptance_control.verified != 511);
  else
    assert(!acceptance_control.failures && acceptance_control.verified == 511);
}

static void terminate_run(unsigned long mode, int status, int returns) {
  memset((void *)&acceptance_control, 0, sizeof(acceptance_control));
  acceptance_initialised = 5; acceptance_zero = 0;
  acceptance_control.mode = mode;
  acceptance_control.target = (unsigned long)(long)status;
  calls = 0; exit_return = returns;
  int outcome = setjmp(finished);
  if (!outcome)
    acceptance_run();
  assert(outcome == (returns ? 1 : 2));
  assert(calls == (mode == ACCEPTANCE_EXIT_REJECT ? 2U : 1U));
  assert(acceptance_control.phase ==
         (returns ? ACCEPTANCE_EXIT_RETURNED : 2));
  assert(acceptance_control.failures == (unsigned long)returns);
  assert(acceptance_control.verified ==
         (mode == ACCEPTANCE_EXIT_REJECT ? 1U : 0U));
}

int main(void) {
  assert(acceptance_run() == 47 && acceptance_initialised == 6 &&
         acceptance_zero == 47 && !calls);
  run(0); run(1); run(0);
  const int statuses[] = {0, 1, -1, INT32_MAX, INT32_MIN};
  for (unsigned int n = 0; n < sizeof(statuses) / sizeof(statuses[0]); n++) {
    terminate_run(ACCEPTANCE_EXIT, statuses[n], 0);
    terminate_run(ACCEPTANCE_EXIT_REJECT, statuses[n], 0);
  }
  terminate_run(ACCEPTANCE_EXIT, -1, 1);
  terminate_run(ACCEPTANCE_EXIT_REJECT, -1, 1);
  puts("PASS: actual C default/persistence/8 IPC cases, reply-corruption "
       "calibration and restart; mock synchronous bridge only");
  puts("PASS: actual C exit/rejected-exit modes, signed arguments and "
       "unexpected-return calibration; mock termination only");
  return 0;
}

#ifndef TEST_RUNTIME_WORKLOAD
#include "../userspace/runtime/internal.h"
orgos_syscall_result_t orgos_syscall_raw(uint64_t operation,
    uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
  (void)operation; (void)a; (void)b; (void)c; (void)d; (void)e; (void)f;
  assert(0 && "existing raw acceptance modes must not use runtime wrappers");
  __builtin_unreachable();
}
#endif
