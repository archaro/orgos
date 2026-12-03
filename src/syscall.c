#include "syscall.h"
#include "syscall_abi.h"
#include "el0_context.h"
#include "ipc.h"

typedef struct {
  int64_t status;
  uint64_t result;
} syscall_result_t;

// Handlers receive values only, with no mutable saved-frame access.
static syscall_result_t dispatch(unsigned int caller,
    const el0_syscall_request_t *call) {
  switch (call->operation) {
    case SYSCALL_IPC_CALL: {
      ipc_result_t reply;
      if (!ipc_call(caller, call->arguments, &reply))
        exception_panic(4, 0, (uintptr_t)dispatch, 0, 5);
      return (syscall_result_t){reply.status, reply.length};
    }
    case SYSCALL_NOP:
    case SYSCALL_GET_CONTEXT_ID:
      for (unsigned int i = 0; i < 6; i++) {
        if (call->arguments[i])
          return (syscall_result_t){SYSCALL_EINVAL, 0};
      }
      return (syscall_result_t){SYSCALL_OK,
        call->operation == SYSCALL_GET_CONTEXT_ID ? caller : 0};
    default:
      return (syscall_result_t){SYSCALL_ENOSYS, 0};
  }
}

bool syscall_service(unsigned int id) {
  el0_syscall_request_t call;
  // Establish ownership and the original sealed space/backing with idle
  // TTBR0 and expired transition pointers before invoking any handler.
  if (!el0_context_syscall_begin(id, &call))
    return false;
  syscall_result_t result = dispatch(id, &call);
  return el0_context_syscall_complete(id, result.status, result.result);
}

bool syscall_resume(unsigned int id) {
  if (!el0_context_resume(id))
    return false;
  el0_context_info_t info;
  if (!el0_context_get_info(id, &info))
    return false;
  return info.state != EL0_CONTEXT_SYSCALL || syscall_service(id);
}
