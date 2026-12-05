// SPDX-License-Identifier: MIT
// Native ordinary C workload and wrappers; no AArch64 startup execution.
#include <assert.h>
#include <limits.h>
#include <setjmp.h>
#include <stdio.h>
#define main runtime_application_main
#include "../userspace/applications/runtime_test/main.c"
#undef main
#include "../userspace/runtime/internal.h"

static jmp_buf completed;
static unsigned int calls, id, inject;
static int exit_status;
static int expected_status;

orgos_syscall_result_t orgos_syscall_raw(uint64_t operation,
    uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
    uint64_t a4, uint64_t a5) {
  calls++;
  assert(!a1 && !a2 && !a3 && !a4 && !a5);
  if (operation == SYSCALL_EXIT) {
    assert(a0 == (uint64_t)(int64_t)expected_status);
    exit_status = expected_status;
    longjmp(completed, 1);
  }
  assert(!a0);
  assert(operation == (calls == 2 ? SYSCALL_GET_CONTEXT_ID : SYSCALL_NOP));
  if (inject == 2 && calls == 1)
    return (orgos_syscall_result_t){SYSCALL_EINVAL, 0};
  if (inject == 3 && calls == 2)
    return (orgos_syscall_result_t){SYSCALL_OK, 2};
  if (inject == 4 && calls == 3)
    return (orgos_syscall_result_t){SYSCALL_EINVAL, 0};
  if (inject == 5 && calls == 3)
    zero ^= 1;
  return (orgos_syscall_result_t){SYSCALL_OK,
      operation == SYSCALL_GET_CONTEXT_ID ? id : 0};
}

__attribute__((noipa)) static int return_status(int status) { return status; }

int main(void) {
  for (id = 0; id < 2; id++) {
    for (inject = 0; inject <= 5; inject++) {
      initialised = inject == 1 ? 38 : 37;
      zero = 0;
      calls = 0;
      expected_status = inject ? (int[]){0, 101, 102, 103, 104, 105}[inject] :
          id ? -17 : 0;
      if (!setjmp(completed)) {
        // C analogue of the two BL instructions, separately target-inspected.
        int status = runtime_application_main();
        assert(inject || id == 0); // Clean ID 1 takes explicit exit in main.
        orgos_exit(status);
      }
      assert(exit_status == expected_status);
      if (!inject)
        assert(calls == 4 && initialised == 38U + id && zero == 73U + id);
    }
  }
  const int statuses[] = {0, 1, -1, -17, INT_MIN, INT_MAX};
  inject = 0;
  for (volatile unsigned int n = 0; n < sizeof(statuses) / sizeof(statuses[0]); n++) {
    expected_status = statuses[n];
    if (!setjmp(completed))
      orgos_exit(return_status(statuses[n]));
    assert(exit_status == expected_status);
  }
  puts("PASS: real C main and production wrappers, both IDs, initialization/"
       "NOP/ID/state failure calibration, explicit EXIT and native returned "
       "signed statuses including both extrema");
  return 0;
}
