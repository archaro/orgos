#include "syscall.h"
#include "syscall_abi.h"
#include "el0_context.h"
#include "ipc.h"
#include "foreground_timing.h"

typedef enum { SYSCALL_RETURN, SYSCALL_TERMINATE, SYSCALL_BLOCK } syscall_action_t;
typedef struct {
  syscall_action_t action;
  union {
    struct { int64_t status; uint64_t result; } returning;
    int32_t exit_status;
    uint64_t deadline_us;
    struct { uint64_t events, resource, deadline; } wait;
  } value;
} syscall_outcome_t;

static syscall_outcome_t returning(int64_t status, uint64_t result) {
  return (syscall_outcome_t){.action = SYSCALL_RETURN,
      .value.returning = {status, result}};
}

// Handlers receive values only, with no mutable saved-frame access.
static syscall_outcome_t dispatch(unsigned int caller,
    const el0_syscall_request_t *call) {
  switch (call->operation) {
    case SYSCALL_WAIT: {
      el0_context_info_t info;
      if (!el0_context_get_info(caller,&info))
        exception_panic(4,0,(uintptr_t)dispatch,0,5);
      if (info.workload!=EL0_WORKLOAD_APPLICATION) return returning(SYSCALL_EACCES,0);
      for (unsigned int n=3;n<6;n++)
        if (call->arguments[n]) return returning(SYSCALL_EINVAL,0);
      return (syscall_outcome_t){.action=SYSCALL_BLOCK,.value.wait={
          call->arguments[0],call->arguments[1],call->arguments[2]}};
    }
    case SYSCALL_SLEEP_UNTIL: {
      el0_context_info_t info;
      if (!el0_context_get_info(caller,&info))
        exception_panic(4,0,(uintptr_t)dispatch,0,5);
      if (info.workload!=EL0_WORKLOAD_APPLICATION) return returning(SYSCALL_EACCES,0);
      for (unsigned int n=1;n<6;n++)
        if (call->arguments[n]) return returning(SYSCALL_EINVAL,0);
      return (syscall_outcome_t){.action=SYSCALL_BLOCK,.value.deadline_us=call->arguments[0]};
    }
    case SYSCALL_EXIT: {
      el0_context_info_t info;
      if (!el0_context_get_info(caller, &info))
        exception_panic(4, 0, (uintptr_t)dispatch, 0, 5);
      if (info.workload != EL0_WORKLOAD_APPLICATION)
        return returning(SYSCALL_EACCES, 0);
      uint64_t encoded = call->arguments[0];
      // Only these two intervals are canonical signed-32 encodings.
      // Subtract the negative interval base before a representable cast;
      // no out-of-range unsigned-to-signed conversion is used.
      if (encoded > INT32_MAX && encoded < UINT64_C(0xffffffff80000000))
        return returning(SYSCALL_EINVAL, 0);
      for (unsigned int i = 1; i < 6; i++)
        if (call->arguments[i])
          return returning(SYSCALL_EINVAL, 0);
      int32_t status = encoded <= INT32_MAX ? (int32_t)encoded :
          INT32_MIN + (int32_t)(encoded - UINT64_C(0xffffffff80000000));
      return (syscall_outcome_t){.action = SYSCALL_TERMINATE,
          .value.exit_status = status};
    }
    case SYSCALL_IPC_CALL: {
      ipc_result_t reply;
      if (!ipc_call(caller, call->arguments, &reply))
        exception_panic(4, 0, (uintptr_t)dispatch, 0, 5);
      return returning(reply.status, reply.length);
    }
    case SYSCALL_NOP:
    case SYSCALL_GET_CONTEXT_ID:
      for (unsigned int i = 0; i < 6; i++) {
        if (call->arguments[i])
          return returning(SYSCALL_EINVAL, 0);
      }
      return returning(SYSCALL_OK,
          call->operation == SYSCALL_GET_CONTEXT_ID ? caller : 0);
    default:
      return returning(SYSCALL_ENOSYS, 0);
  }
}

bool syscall_service(process_ref_t reference) {
  if (!el0_context_associated(reference)) return false;
  unsigned int id = reference.slot;
  el0_syscall_request_t call;
  // Claim with idle TTBR0 and expired transition pointers before dispatch.
  if (!el0_context_syscall_begin(id, &call))
    return false;
  foreground_timing_token_t sample = foreground_timing_begin();
  syscall_outcome_t outcome = dispatch(id, &call);
  foreground_timing_end(FOREGROUND_DISPATCH, sample);
  bool completed = outcome.action == SYSCALL_BLOCK ?
      (call.operation==SYSCALL_WAIT ? el0_context_syscall_wait(reference,
          outcome.value.wait.events,outcome.value.wait.resource,outcome.value.wait.deadline) :
       el0_context_syscall_sleep(reference,outcome.value.deadline_us)) :
      outcome.action == SYSCALL_TERMINATE ?
      el0_context_syscall_exit(id, outcome.value.exit_status) :
      el0_context_syscall_complete(id, outcome.value.returning.status,
          outcome.value.returning.result);
  if (!completed)
    exception_panic(4, 0, (uintptr_t)syscall_service, 0, 5);
  return true;
}

bool syscall_resume(process_ref_t reference) {
  if (!el0_context_associated(reference)) return false;
  unsigned int id = reference.slot;
  foreground_timing_token_t sample = foreground_timing_begin();
  bool resumed = el0_context_resume(reference);
  foreground_timing_end(FOREGROUND_RESUME, sample);
  if (!resumed)
    return false;
  el0_context_info_t info;
  if (!el0_context_get_info(id, &info))
    return false;
  return info.state != EL0_CONTEXT_SYSCALL || syscall_service(reference);
}
