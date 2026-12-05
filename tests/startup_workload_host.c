// SPDX-License-Identifier: MIT
// Native production workload/wrappers/memory; no AArch64 startup execution.
#include <assert.h>
#include <limits.h>
#include <setjmp.h>
#include <stddef.h>
#include <stdio.h>

static void *checked_memset(void *, int, size_t);
static void *checked_memcpy(void *restrict, const void *restrict, size_t);
static void *checked_memmove(void *, const void *, size_t);
static int checked_memcmp(const void *, const void *, size_t);
#define memset checked_memset
#define memcpy checked_memcpy
#define memmove checked_memmove
#define memcmp checked_memcmp
#define main runtime_application_main
#include "../userspace/applications/runtime_test/main.c"
#undef main
#undef memset
#undef memcpy
#undef memmove
#undef memcmp
#include "../userspace/runtime/internal.h"

// Separate object: production common/memory.c, renamed only for calibration.
void *orgos_memset(void *, int, size_t);
void *orgos_memcpy(void *restrict, const void *restrict, size_t);
void *orgos_memmove(void *, const void *, size_t);
int orgos_memcmp(const void *, const void *, size_t);
static jmp_buf completed;
static unsigned int calls, id, inject, memory_calls[4];
static int exit_status, expected_status;
static unsigned char *stack_reply;

static void *checked_memset(void *p, int c, size_t n) {
  memory_calls[0]++;
  void *r = orgos_memset(p, c, n);
  if (inject == 6 && c == 0x1a5 && n)
    ((unsigned char *)p)[0] ^= 1;
  return r;
}
static void *checked_memcpy(void *restrict p, const void *restrict q, size_t n) {
  memory_calls[1]++;
  void *r = orgos_memcpy(p, q, n);
  if (inject == 7 && q == request && n == 16)
    ((unsigned char *)p)[0] ^= 1;
  if (inject == 11 && !n)
    ((unsigned char *)p)[0] ^= 1;
  return r;
}
static void *checked_memmove(void *p, const void *q, size_t n) {
  memory_calls[2]++;
  void *r = orgos_memmove(p, q, n);
  if ((inject == 8 && n == 10) || (inject == 9 && n == 11))
    ((unsigned char *)p)[0] ^= 1;
  return r;
}
static int checked_memcmp(const void *p, const void *q, size_t n) {
  memory_calls[3]++;
  return inject == 10 && n == 1 ? 0 : orgos_memcmp(p, q, n);
}

orgos_syscall_result_t orgos_syscall_raw(uint64_t operation,
    uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
    uint64_t a4, uint64_t a5) {
  calls++;
  if (operation == SYSCALL_EXIT) {
    assert(!a1 && !a2 && !a3 && !a4 && !a5);
    assert(a0 == (uint64_t)(int64_t)expected_status);
    exit_status = expected_status;
    longjmp(completed, 1);
  }
  if (calls <= 3) {
    assert(!a0 && !a1 && !a2 && !a3 && !a4 && !a5);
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
  assert(operation == SYSCALL_IPC_CALL && a0 == IPC_ENDPOINT_ECHO);
  assert(a1 == (calls == 6 ? UINT64_MAX : IPC_ECHO));
  if (calls == 7) {
    assert(!a2 && !a3 && !a4 && !a5); // Typed empty canonicalisation.
    if (inject == 20)
      private.bytes[0] ^= 1;
    if (inject == 21)
      zero ^= 1;
    return (orgos_syscall_result_t){SYSCALL_OK, inject == 19 ? 1 : 0};
  }
  assert(a3 == 16 && a5 == 16);
  if (calls == 4) {
    assert(a2 == (uintptr_t)request && a4 == (uintptr_t)private.bytes);
    if (inject == 12)
      return (orgos_syscall_result_t){SYSCALL_EFAULT, 0};
  } else if (calls == 5) {
    assert(a2 == (uintptr_t)private.bytes);
    stack_reply = (unsigned char *)(uintptr_t)a4;
  } else {
    assert(calls == 6 && a2 == (uintptr_t)stack_reply &&
        a4 == (uintptr_t)private.bytes);
    if (inject == 18)
      private.bytes[0] ^= 1;
    return (orgos_syscall_result_t){inject == 17 ? SYSCALL_OK : SYSCALL_ENOSYS, 0};
  }
  orgos_memcpy((void *)(uintptr_t)a4, (const void *)(uintptr_t)a2, 16);
  if ((inject == 13 && calls == 4) || (inject == 16 && calls == 5))
    ((unsigned char *)(uintptr_t)a4)[0] ^= 1;
  if (inject == 14 && calls == 4)
    private.right[0] ^= 1;
  return (orgos_syscall_result_t){SYSCALL_OK,
      inject == 15 && calls == 5 ? 15 : 16};
}

__attribute__((noipa)) static int return_status(int status) { return status; }

int main(void) {
  static const int failures[] = {0, 101, 102, 103, 104, 105, 107, 108, 109,
      110, 111, 112, 113, 114, 114, 115, 116, 117, 118, 119, 120, 121};
  for (id = 0; id < 2; id++) {
    for (inject = 0; inject < sizeof(failures) / sizeof(failures[0]); inject++) {
      initialised = inject == 1 ? 38 : 37;
      zero = 0;
      calls = 0;
      orgos_memset(memory_calls, 0, sizeof(memory_calls));
      expected_status = inject ? failures[inject] : id ? 0 : -23;
      if (!setjmp(completed)) {
        int status = runtime_application_main();
        assert(inject || id == 0); // Clean ID 1 explicitly exits inside main.
        orgos_exit(status); // Native C analogue of target-inspected startup.
      }
      assert(exit_status == expected_status);
      if (!inject) {
        assert(calls == 8 && initialised == 38U + id && zero == 73U + id);
        for (unsigned int n = 0; n < 4; n++)
          assert(memory_calls[n] > 0);
      }
    }
  }
  const int statuses[] = {0, 1, -1, -17, -23, INT_MIN, INT_MAX};
  inject = 0;
  for (volatile unsigned int n = 0; n < sizeof(statuses) / sizeof(statuses[0]); n++) {
    expected_status = statuses[n];
    if (!setjmp(completed))
      orgos_exit(return_status(statuses[n]));
    assert(exit_status == expected_status);
  }
  puts("PASS: real C main, wrappers and all four production memory bodies; "
       "both IDs, 21 failure calibrations per ID, 8-call IPC sequence, "
       "negative main return/explicit EXIT and signed extrema (native)");
  return 0;
}
