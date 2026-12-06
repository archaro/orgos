#include "application_console_diag.h"
#include "application_diagnostics.h"
#include "application_diag_support.h"
#include "ipc_internal.h"
#include "ipc_abi.h"
#include "console_abi.h"
#include "syscall.h"
#include "syscall_abi.h"
#include "user_memory.h"
#include "terminal.h"
#include "string.h"

#if APPLICATION_ACCEPTANCE_DIAGNOSTICS
#include "application.acceptance.h"
#include "../userspace/applications/acceptance/acceptance.h"

static unsigned int api_observed;

bool application_console_prepare(unsigned int id, bool api) {
  api_observed = 0;
  struct acceptance_control control = {
    .mode = api ? ACCEPTANCE_CONSOLE_API : ACCEPTANCE_CONSOLE};
  return user_memory_copy_to(id, APP_ACCEPTANCE_CONTROL, &control,
      sizeof(control));
}

// Genuine NOP/claim, synthetic EL1 arguments, production table/transport.
// Successful terminal cases deliberately have zero UART side effects.
static bool transport_cases(unsigned int id) {
  const uint64_t c = application_image.constants.start;
  const uint64_t b = APP_ACCEPTANCE_CONTROL +
      offsetof(struct acceptance_control, buffer);
  const uint64_t end = application_image.writable.end;
  const struct {
    uint64_t endpoint, op, request, length, reply, capacity;
    int64_t status;
    unsigned int calls, bytes;
  } cases[] = {
    {2, 0, 0, 0, 0, 0, SYSCALL_OK, 1, 0},
    {2, 1, 0, 0, b, 16, SYSCALL_OK, 1, 4},
    {2, 0, c, 1, b, 16, SYSCALL_EINVAL, 1, 0},
    {2, 1, c, 1, b, 3, SYSCALL_ENOBUFS, 1, 0},
    {2, UINT64_MAX, 0, 0, b, 16, SYSCALL_ENOSYS, 1, 0},
    {2, 1, application_image.text.start, 1, b, 16, SYSCALL_EFAULT, 0, 0},
    {2, 1, 0, 0, c, 4, SYSCALL_EFAULT, 0, 0},
    // Four actual reply bytes would fit; the advertised eight do not.
    {2, 1, 0, 0, end - 4, 8, SYSCALL_EFAULT, 0, 0},
    {2, 1, c, (UINT64_C(1) << 32) | 1, b, 16, SYSCALL_EMSGSIZE, 0, 0},
    {2, 0, 0, 0, b, 257, SYSCALL_EMSGSIZE, 0, 0},
    {2, 0, c, 0, b, 16, SYSCALL_EINVAL, 0, 0},
    {(UINT64_C(1) << 32) | 2, 0, 0, 0, b, 16, SYSCALL_ENOENT, 0, 0},
    {IPC_ENDPOINT_ECHO, IPC_ECHO, c, 1, b, 16, SYSCALL_OK, 1, 1}
  };
  bool ok = true;
  for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
    unsigned char expected[64], actual[64];
    memset(expected, 0xa5, sizeof(expected));
    if (!user_memory_copy_to(id, b, expected, sizeof(expected)))
      return false;
    uint64_t args[6] = {cases[i].endpoint, cases[i].op, cases[i].request,
      cases[i].length, cases[i].reply, cases[i].capacity};
    ipc_outcome_t outcome;
    bool transferred = ipc_transfer(id, args, ipc_endpoints,
        ipc_endpoint_count, &outcome);
    if (cases[i].bytes == 4)
      memset(expected, 0, 4);
    if (cases[i].bytes == 1)
      expected[0] = application_image.constants.backing[0];
    ok &= transferred && outcome.invariant == IPC_INVARIANT_NONE &&
        outcome.result.status == cases[i].status &&
        outcome.result.length == cases[i].bytes &&
        outcome.invocations == cases[i].calls &&
        user_memory_copy_from(id, actual, b, sizeof(actual)) &&
        !memcmp(actual, expected, sizeof(actual));
  }
  return ok;
}

static bool peer_preserved(unsigned int peer) {
  el0_context_info_t info;
  exception_frame_t frame;
  application_diag_snapshot_t *before = &app_diag.before[peer];
  bool framed = el0_context_get_frame(peer, &frame);
  return el0_context_get_info(peer, &info) &&
      el0_diag_same_context(&info, &before->info) &&
      framed == before->has_frame &&
      (!framed || !memcmp(&frame, &before->frame, sizeof(frame))) &&
      !memcmp(el0_stack_backing(peer), before->stack, EL0_APP_PAGE_SIZE) &&
      !memcmp(application_data_backing(peer), before->data, EL0_APP_PAGE_SIZE);
}

static bool api_arguments(const exception_frame_t *frame,
    unsigned long phase) {
  const uint64_t *a = frame->x;
  if (frame->elr != APP_ORGOS_SYSCALL_RESUME)
    return false;
  switch (phase) {
    case 4: return !a[2] && !a[3] && !a[4] && !a[5];
    case 5: return !a[2] && !a[3] && a[4] && a[5] == 4;
    case 6: return !a[2] && !a[3] && a[4] &&
        a[5] == ((UINT64_C(1) << 32) | 1);
    case 7: return a[2] && a[3] == ((UINT64_C(1) << 32) | 1) &&
        a[4] && a[5] == 4;
    case 8: return !a[2] && !a[3] && a[4] == APP_ACCEPTANCE_ENTRY && a[5] == 1;
    case 9: return !a[2] && a[3] == 1 && a[4] && a[5] == 4;
    default: return phase == 1 || phase == 2;
  }
}

application_console_step_t application_console_step(unsigned int id,
    uint64_t instance) {
  terminal_info_t owner = terminal_get_info();
  el0_context_info_t info;
  if (owner.state != TERMINAL_APPLICATION || owner.context_id != id ||
      owner.instance != instance || !el0_context_get_info(id, &info) ||
      info.instance != instance || info.workload != EL0_WORKLOAD_APPLICATION ||
      (info.state != EL0_CONTEXT_READY && info.state != EL0_CONTEXT_YIELDED))
    return APP_CONSOLE_FAILED;
  app_diag_snapshot();
  if (!el0_context_resume(id))
    return APP_CONSOLE_FAILED;
  struct acceptance_control control;
  el0_syscall_request_t call;
  if (!el0_context_get_info(id, &info) ||
      info.state != EL0_CONTEXT_SYSCALL || !peer_preserved(1U - id) ||
      !user_memory_copy_from(id, &control, APP_ACCEPTANCE_CONTROL,
          sizeof(control)))
    return APP_CONSOLE_FAILED;
  bool api = control.mode == ACCEPTANCE_CONSOLE_API;
  if (!api && control.mode != ACCEPTANCE_CONSOLE)
    return APP_CONSOLE_FAILED;
  bool ok;
  if (control.phase == 0) {
    if (!el0_context_syscall_begin(id, &call))
      return APP_CONSOLE_FAILED;
    ok = call.operation == SYSCALL_NOP;
    for (unsigned int i = 0; i < 6; i++)
      ok &= call.arguments[i] == 0;
    if (!api)
      ok &= transport_cases(id);
    // Always release the genuine claim, including a failed diagnostic.
    ok = el0_context_syscall_complete(id, SYSCALL_OK, 0) && ok;
  } else {
    exception_frame_t pending;
    bool console_phase = control.phase == 1 || control.phase == 2 ||
        (api && control.phase >= 4 && control.phase <= 9);
    uint64_t selector = control.phase == 1 || control.phase == 5 ||
        control.phase == 7 || control.phase == 9 ?
        IPC_CONSOLE_WRITE : IPC_CONSOLE_READ;
    ok = el0_context_get_frame(id, &pending) &&
        (console_phase ?
         pending.x[8] == SYSCALL_IPC_CALL &&
          pending.x[0] == IPC_ENDPOINT_CONSOLE &&
          pending.x[1] == selector &&
          (!api || api_arguments(&pending, control.phase)) :
         control.phase == 3 && pending.x[8] == SYSCALL_NOP);
    if (ok)
      ok = syscall_service(id);
    if (ok && api && control.phase >= 4 && control.phase <= 9) {
      exception_frame_t completed;
      int64_t status = control.phase <= 5 ? SYSCALL_OK :
          control.phase <= 7 ? SYSCALL_EMSGSIZE : SYSCALL_EFAULT;
      ok = el0_context_get_frame(id, &completed) &&
          completed.x[0] == (uint64_t)status &&
          completed.x[1] == (control.phase == 5 ? 4U : 0U);
      if (ok)
        api_observed |= 1U << (control.phase - 4);
    }
  }
  if (!ok || !peer_preserved(1U - id) || control.failures)
    return APP_CONSOLE_FAILED;
  if (control.phase != 3)
    return APP_CONSOLE_MORE;
  return control.verified == (api ? 0x1ffU : 7U) &&
      (!api || api_observed == 0x3f) && control.result ==
      (api ? sizeof(ACCEPTANCE_CONSOLE_API_MARKER) - 1 :
       sizeof(ACCEPTANCE_CONSOLE_MARKER) - 1) &&
      control.context_id == ACCEPTANCE_CONSOLE_INPUT_SIZE &&
      !memcmp(control.buffer, api ? ACCEPTANCE_CONSOLE_API_INPUT : "uart",
          ACCEPTANCE_CONSOLE_INPUT_SIZE) ?
      APP_CONSOLE_DONE : APP_CONSOLE_FAILED;
}
#else
bool application_console_prepare(unsigned int id, bool api) {
  (void)id;
  (void)api;
  return false;
}
application_console_step_t application_console_step(unsigned int id,
    uint64_t instance) {
  (void)id;
  (void)instance;
  return APP_CONSOLE_FAILED;
}
#endif
