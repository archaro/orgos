// SPDX-License-Identifier: MIT
// Production C wrappers, native substitute for the architecture bridge only.
#include <assert.h>
#include <limits.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#include <orgos/syscall.h>
#include <orgos/ipc.h>
#include "../userspace/runtime/internal.h"

static uint64_t operation, arguments[6];
static orgos_syscall_result_t response;
static int escape_exit, publish_reply;
static unsigned int calls;
static jmp_buf exited;

orgos_syscall_result_t orgos_syscall_raw(uint64_t op,
    uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
  operation = op;
  uint64_t args[] = {a, b, c, d, e, f};
  memcpy(arguments, args, sizeof(args));
  calls++;
  if (escape_exit)
    longjmp(exited, 1);
  if (publish_reply) {
    assert(op == SYSCALL_IPC_CALL && d == 8 && f == 8);
    memcpy((void *)(uintptr_t)e, (const void *)(uintptr_t)c, 8);
  }
  return response;
}

static void zero_arguments(void) {
  for (unsigned int n = 0; n < 6; n++)
    assert(!arguments[n]);
}

static void ipc(uint64_t endpoint, uint64_t op, const void *request,
    size_t length, void *reply, size_t capacity) {
  unsigned int before = calls;
  orgos_ipc_result_t r = orgos_ipc_call(endpoint, op, request, length,
                                      reply, capacity);
  assert(calls == before + 1 && operation == SYSCALL_IPC_CALL);
  assert(arguments[0] == endpoint && arguments[1] == op &&
         arguments[2] == (length ? (uintptr_t)request : 0) &&
         arguments[3] == length &&
         arguments[4] == (capacity ? (uintptr_t)reply : 0) &&
         arguments[5] == capacity);
  assert(r.status == response.status &&
         r.length == (response.status == SYSCALL_OK ? response.result : 0));
}

int main(void) {
  const int64_t statuses[] = {SYSCALL_OK, SYSCALL_ENOSYS, SYSCALL_EINVAL,
      SYSCALL_EFAULT, SYSCALL_EMSGSIZE, SYSCALL_ENOENT, SYSCALL_EACCES,
      SYSCALL_ENOBUFS, INT64_MIN};
  const uint64_t ids[] = {0, 1, UINT64_MAX};
  unsigned char request[8] = {0, 0xff, 0x80, 7, 9, 1, 4, 3}, reply[8] = {0};
  assert((uintptr_t)request > UINT32_MAX && (uintptr_t)reply > UINT32_MAX);
  for (unsigned int s = 0; s < sizeof(statuses) / sizeof(statuses[0]); s++) {
    response = (orgos_syscall_result_t){statuses[s], UINT64_MAX};
    unsigned int before = calls;
    assert(orgos_nop() == statuses[s] && calls == before + 1 &&
           operation == SYSCALL_NOP);
    zero_arguments();
    for (unsigned int n = 0; n < 3; n++) {
      response.result = ids[n];
      orgos_context_result_t c = orgos_get_context_id();
      assert(operation == SYSCALL_GET_CONTEXT_ID && c.status == statuses[s] &&
             c.context_id == (statuses[s] == SYSCALL_OK ? ids[n] : 0));
      zero_arguments();
      ipc(UINT64_C(0xfedcba9876543210), UINT64_C(0x9876543210abcdef),
          request, SIZE_MAX, reply, SIZE_MAX - 3);
      ipc(IPC_ENDPOINT_ECHO, IPC_ECHO, request, 0, reply, 0);
      ipc(IPC_ENDPOINT_ECHO, IPC_ECHO, request, 0, reply, sizeof(reply));
      ipc(IPC_ENDPOINT_ECHO, IPC_ECHO, request, sizeof(request), reply, 0);
    }
  }
  response = (orgos_syscall_result_t){SYSCALL_OK, 8};
  publish_reply = 1;
  ipc(IPC_ENDPOINT_ECHO, IPC_ECHO, request, sizeof(request), reply, sizeof(reply));
  assert(!memcmp(request, reply, sizeof(reply))); // Ordinary nonvolatile bytes.
  publish_reply = 0;
  const struct { int status; uint64_t encoded; } exits[] = {
    {0, 0}, {1, 1}, {-1, UINT64_MAX}, {-17, UINT64_C(0xffffffffffffffef)},
    {INT32_MAX, UINT64_C(0x7fffffff)},
    {INT32_MIN, UINT64_C(0xffffffff80000000)}
  };
  escape_exit = 1;
  for (unsigned int n = 0; n < sizeof(exits) / sizeof(exits[0]); n++) {
    if (!setjmp(exited))
      orgos_exit(exits[n].status);
    assert(operation == SYSCALL_EXIT && arguments[0] == exits[n].encoded);
    for (unsigned int a = 1; a < 6; a++)
      assert(!arguments[a]);
  }
  escape_exit = 0;
  // A returning bridge must reach the actual production trap, not a loop.
  pid_t child = fork();
  assert(child >= 0);
  if (!child) {
    struct rlimit no_core = {0, 0};
    assert(setrlimit(RLIMIT_CORE, &no_core) == 0);
    response = (orgos_syscall_result_t){SYSCALL_EINVAL, 0};
    orgos_exit(-17);
  }
  int status;
  assert(waitpid(child, &status, 0) == child && WIFSIGNALED(status) &&
         WTERMSIG(status) == SIGILL);
  printf("PASS: %u production-wrapper calls; exact full-width arguments/results, "
         "zero ID, empty canonicalisation, signed EXIT and isolated return trap\n",
         calls);
  return 0;
}
