// SPDX-License-Identifier: MIT
// Execute the real acceptance C mode and wrappers with a synchronous bridge
// substitute. This establishes C behaviour, not AArch64 transition evidence.
#define TEST_RUNTIME_WORKLOAD
#define main existing_acceptance_main
#include "application_workload_host.c"
#undef main
#include "../userspace/runtime/internal.h"

static unsigned int runtime_calls, runtime_id, calibration;
static int poison_reply, poison_id, poison_guard;

orgos_syscall_result_t orgos_syscall_raw(uint64_t operation,
    uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
  assert(acceptance_control.mode == ACCEPTANCE_WRAPPERS);
  runtime_calls++;
  assert(acceptance_control.phase == runtime_calls);
  if (runtime_calls == 1 || runtime_calls == 2) {
    assert(operation == (runtime_calls == 1 ? SYSCALL_NOP : SYSCALL_GET_CONTEXT_ID));
    assert(!a && !b && !c && !d && !e && !f);
    return (orgos_syscall_result_t){0, runtime_calls == 2 ?
        runtime_id + (unsigned int)poison_id : 0};
  }
  if (runtime_calls == ACCEPTANCE_WRAPPER_CALLS) {
    assert(operation == SYSCALL_EXIT && !b && !c && !d && !e && !f);
    assert(a == (runtime_id ? 23 : UINT64_C(0xffffffffffffffef)));
    longjmp(finished, 3);
  }
  assert(operation == SYSCALL_IPC_CALL && a == IPC_ENDPOINT_ECHO);
  assert(b == (runtime_calls == 5 ? UINT64_MAX : IPC_ECHO));
  uintptr_t private = (uintptr_t)acceptance_wrapper_buffer.data;
  uintptr_t stack = acceptance_control.stack +
      offsetof(struct acceptance_wrapper_buffer, data);
  assert(c == (runtime_calls == 4 ? private :
      runtime_calls == 6 || runtime_calls == 7 ? 0 :
      (uintptr_t)acceptance_constants));
  assert(d == (runtime_calls == 6 || runtime_calls == 7 ? 0 : 16));
  assert(e == (runtime_calls == 7 || runtime_calls == 8 ? 0 :
      runtime_calls == 4 || runtime_calls == 5 ? stack : private));
  assert(f == (runtime_calls == 7 || runtime_calls == 8 ? 0 : 16));
  if (runtime_calls == 5)
    return (orgos_syscall_result_t){SYSCALL_ENOSYS, 0};
  if (runtime_calls == 8)
    return (orgos_syscall_result_t){SYSCALL_ENOBUFS, 0};
  if (d) {
    memcpy((void *)e, (const void *)c, d);
    if (poison_reply && runtime_calls == 3)
      ((unsigned char *)e)[0] ^= 1;
    if (poison_guard && runtime_calls == 3)
      acceptance_wrapper_buffer.right[7] ^= 1;
  }
  return (orgos_syscall_result_t){SYSCALL_OK, d};
}

int main(void) {
  for (runtime_id = 0; runtime_id < 2; runtime_id++) {
    for (calibration = 0; calibration < 4; calibration++) {
      memset((void *)&acceptance_control, 0, sizeof(acceptance_control));
      acceptance_initialised = 5; acceptance_zero = 0;
      acceptance_control.mode = ACCEPTANCE_WRAPPERS;
      acceptance_control.target = runtime_id;
      runtime_calls = calls = 0;
      poison_reply = calibration == 1; poison_id = calibration == 2;
      poison_guard = calibration == 3;
      int outcome = setjmp(finished);
      if (!outcome)
        acceptance_run();
      assert(outcome == 3 && runtime_calls == ACCEPTANCE_WRAPPER_CALLS && !calls);
      assert(acceptance_control.phase == ACCEPTANCE_WRAPPER_CALLS &&
             acceptance_control.result == 47 && acceptance_initialised == 6 &&
             acceptance_zero == 47);
      assert(calibration ? acceptance_control.failures &&
             acceptance_control.verified != 255 :
             !acceptance_control.failures && acceptance_control.verified == 255);
    }
  }
  puts("PASS: actual acceptance wrapper-mode C and production wrappers; both IDs, "
       "ordinary replies/guards, signed exit and corruption/ID calibration; "
       "guard-corruption calibration; mock bridge only");
  return 0;
}
