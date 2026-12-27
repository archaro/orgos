#include "ipc_internal.h"
#include "ipc_abi.h"
#include "syscall_abi.h"
#include "el0_context.h"
#include "user_memory.h"
#include "string.h"
#include "console_output.h"

// The service claim serialises callers; this additionally excludes a
// handler recursively invoking IPC under its still-owned claim.
static bool transferring;

bool ipc_transfer(unsigned int caller, const uint64_t arguments[6],
    const ipc_endpoint_t *table, size_t count, ipc_outcome_t *outcome) {
  if (!arguments || !outcome || !el0_context_syscall_owned(caller))
    return false;
  *outcome = (ipc_outcome_t){0};
  if (transferring) {
    outcome->invariant = IPC_INVARIANT_NESTED;
    return true;
  }
  transferring = true;
  int64_t status = SYSCALL_OK;
  uint64_t request_va = arguments[2], length = arguments[3];
  uint64_t reply_va = arguments[4], capacity = arguments[5];
  // Compare full-width sizes before converting them for the bounded copy.
  if (length > IPC_MAX_REQUEST || capacity > IPC_MAX_REPLY) {
    status = SYSCALL_EMSGSIZE;
    goto done;
  }
  if ((!length && request_va) || (!capacity && reply_va)) {
    status = SYSCALL_EINVAL;
    goto done;
  }
  const ipc_endpoint_t *endpoint =
      ipc_endpoint_lookup(table, count, arguments[0]);
  if (!endpoint) {
    status = SYSCALL_ENOENT;
    goto done;
  }
  // The exact foreground claim above already establishes bounded caller,
  // live instance, valid workload and owned mappings. Availability is not
  // slot policy; handlers independently enforce their domain restrictions.
  if (!endpoint->enabled || !endpoint->handle) {
    status = SYSCALL_EACCES;
    goto done;
  }
  if (length && !user_memory_validate(caller, request_va, (size_t)length,
      USER_MEMORY_READ)) {
    status = SYSCALL_EFAULT;
    goto done;
  }
  if (capacity && !user_memory_validate(caller, reply_va, (size_t)capacity,
      USER_MEMORY_WRITE)) {
    status = SYSCALL_EFAULT;
    goto done;
  }
  // 512 bytes total, on the permanent 16 KiB EL1 stack, after the transient
  // exception/transition frames expired. Neither buffer escapes this call.
  unsigned char request[IPC_MAX_REQUEST], reply[IPC_MAX_REPLY];
  memset(request, 0, sizeof(request));
  memset(reply, 0, sizeof(reply));
  if (length && !user_memory_copy_from(caller, request, request_va,
      (size_t)length)) {
    outcome->invariant = IPC_INVARIANT_COPY_IN;
    goto done;
  }
  // Both entire extents were admitted, and the request is fully staged.
  outcome->invocations++;
  ipc_result_t response = endpoint->handle(caller, arguments[1], request,
      (size_t)length, reply, (size_t)capacity);
  if (response.status > SYSCALL_OK || response.status < SYSCALL_ENOBUFS) {
    outcome->invariant = IPC_INVARIANT_STATUS;
    goto done;
  }
  if (response.length > capacity || response.length > IPC_MAX_REPLY ||
      (response.status != SYSCALL_OK && response.length != 0)) {
    outcome->invariant = IPC_INVARIANT_LENGTH;
    goto done;
  }
  status = response.status;
  if (status != SYSCALL_OK)
    goto done;
  if (response.length && !user_memory_copy_to(caller, reply_va, reply,
      (size_t)response.length)) {
    outcome->invariant = IPC_INVARIANT_COPY_OUT;
    goto done;
  }
  outcome->result.length = response.length;
done:
  outcome->result.status = status;
  transferring = false;
  return true;
}

bool ipc_call(unsigned int caller, const uint64_t arguments[6],
    ipc_result_t *result) {
  if (!result)
    return false;
  ipc_outcome_t outcome;
  if (!ipc_transfer(caller, arguments, ipc_endpoints, ipc_endpoint_count,
      &outcome))
    return false;
  if (outcome.invariant != IPC_INVARIANT_NONE) {
    console_printf("IPC invariant failure: %u\n", outcome.invariant);
    exception_panic(4, 0, (uintptr_t)ipc_call, 0, 5);
  }
  *result = outcome.result;
  return true;
}
