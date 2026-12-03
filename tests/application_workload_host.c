// Native execution of the actual C workload with a synchronous mock bridge.
// No AArch64 instruction execution, MMU, fault or trap ownership is implied.
#include <assert.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../userspace/acceptance.c"

const unsigned char acceptance_entry[4];
__asm__(".global __app_rodata_end\n"
        ".set __app_rodata_end, acceptance_constants+16\n");
static jmp_buf finished;
static unsigned int calls, dispatches;
static int corrupt;

static int inside(unsigned long address, unsigned long length,
    unsigned long start, unsigned long capacity) {
  return address >= start && address - start < capacity &&
      length <= capacity - (address - start);
}

struct acceptance_reply acceptance_call(unsigned long operation,
    unsigned long endpoint, unsigned long selector, unsigned long request,
    unsigned long length, unsigned long reply, unsigned long capacity) {
  calls++;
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

int main(void) {
  assert(acceptance_run() == 47 && acceptance_initialised == 6 &&
         acceptance_zero == 47 && !calls);
  run(0); run(1); run(0);
  puts("PASS: actual C default/persistence/8 IPC cases, reply-corruption "
       "calibration and restart; mock synchronous bridge only");
}
