// SPDX-License-Identifier: MIT
#include <orgos/ipc.h>
#include "internal.h"

orgos_ipc_result_t orgos_ipc_call(uint64_t endpoint, uint64_t operation,
    const void *request, size_t request_length,
    void *reply, size_t reply_capacity) {
  orgos_syscall_result_t r = orgos_syscall_raw(SYSCALL_IPC_CALL,
      endpoint, operation, request_length ? (uintptr_t)request : 0,
      request_length, reply_capacity ? (uintptr_t)reply : 0, reply_capacity);
  return (orgos_ipc_result_t){r.status,
      r.status == SYSCALL_OK ? (size_t)r.result : 0};
}
