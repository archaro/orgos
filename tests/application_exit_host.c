// Production lifecycle/dispatch under synthetic hardware, never EL0 execution.
#define TEST_EXIT
#include "context_fixture.h"

static unsigned int cases;

static void prepare(unsigned int id, bool application,
    const el0_syscall_request_t *call) {
  assert(el0_context_reset(0) && el0_context_reset(1));
  custom_call = application;
  next_call = *call;
  if (application) {
    assert(el0_context_start_application(id));
  } else {
    exception_frame_t initial = {.elr = (uintptr_t)__el0_text_start,
        .sp = EL0_STACK_TOP, .sp_el0 = EL0_STACK_TOP};
    initial.x[8] = call->operation;
    memcpy(initial.x, call->arguments, sizeof(call->arguments));
    assert(el0_context_start(id, &initial));
  }
  assert(el0_context_start_application(1U - id));
  assert(el0_context_resume(id));
  assert(contexts[id].info.state == EL0_CONTEXT_SYSCALL);
}

static void result_case(unsigned int id, bool application,
    el0_syscall_request_t call, int64_t error, int32_t status) {
  prepare(id, application, &call);
  // Synthetic prior observations must survive either completion path.
  contexts[id].info.result = UINT64_C(0xabcdef1234567890);
  contexts[id].info.yields = 7;
  fixture_capture();
  assert(syscall_service(id));
  el0_slot_t expected = fixture_saved.slots[id];
  if (error) {
    expected.info.state = EL0_CONTEXT_YIELDED;
    expected.saved.x[0] = (uint64_t)error;
    expected.saved.x[1] = 0;
  } else {
    expected.info.state = EL0_CONTEXT_EXITED;
    expected.info.completion_reason = EL0_COMPLETION_APPLICATION_EXIT;
    expected.info.exit_status = status;
  }
  fixture_saved.slots[id] = expected;
  fixture_unchanged(); // Both pages, peer, full frame and every semantic info field.
  assert(!servicing);
  fixture_capture();
  assert(!el0_context_syscall_exit(id, 123));
  assert(!el0_context_syscall_complete(id, 0, 0));
  assert(!el0_context_syscall_exit(2, 0));
  assert(!el0_context_syscall_exit(UINT32_MAX, 0));
  fixture_unchanged();
  if (!error) {
    assert(!el0_context_resume(id) && !syscall_resume(id));
    assert(!user_memory_validate(id, EL0_STACK_VA, 1, USER_MEMORY_READ));
    assert(!user_memory_validate(id, EL0_APP_DATA_VA, 1, USER_MEMORY_WRITE));
    fixture_unchanged();
    // Released bytes may change independently of retained observations.
    memset(stacks[id], 0xa5, 4096);
    memset(data_pages[id], 0x5a, 4096);
    assert(el0_diag_same_context(&contexts[id].info, &expected.info));
    assert(!memcmp(&contexts[id].saved, &expected.saved,
                   sizeof(exception_frame_t)));
    uint64_t old = contexts[id].info.instance;
    assert(el0_context_start_application(id));
    fixture_initialised(id);
    assert(contexts[id].info.instance > old);
  }
  cases++;
}

static void ownership(unsigned int id) {
  el0_syscall_request_t call = {.operation = SYSCALL_EXIT};
  prepare(id, true, &call);
  fixture_capture();
  assert(!el0_context_syscall_exit(id, 0)); // Pending but unclaimed.
  fixture_unchanged();
  assert(el0_context_resume(1U - id)); // Peer pending too.
  el0_syscall_request_t copied;
  assert(el0_context_syscall_begin(1U - id, &copied));
  fixture_capture();
  assert(!el0_context_syscall_exit(id, 0));
  assert(!el0_context_syscall_complete(id, 0, 0));
  fixture_unchanged();
  assert(el0_context_syscall_exit(1U - id, -7));
  assert(el0_context_syscall_begin(id, &copied));
  assert(el0_context_syscall_complete(id, SYSCALL_EINVAL, 0));
  fixture_capture();
  assert(!el0_context_syscall_exit(id, 0)); // After ordinary completion.
  fixture_unchanged();
  // Ineligible but genuinely claimed DIAGNOSTIC request.
  prepare(id, false, &call);
  assert(el0_context_syscall_begin(id, &copied));
  fixture_capture();
  assert(!el0_context_syscall_exit(id, 0));
  fixture_unchanged();
  assert(el0_context_syscall_complete(id, SYSCALL_EACCES, 0));
  const el0_context_state_t states[] = {EL0_CONTEXT_EMPTY, EL0_CONTEXT_READY,
      EL0_CONTEXT_RUNNING, EL0_CONTEXT_YIELDED, EL0_CONTEXT_EXITED,
      EL0_CONTEXT_FAULTED};
  for (unsigned int n = 0; n < sizeof(states) / sizeof(states[0]); n++) {
    contexts[id].info.state = states[n];
    servicing = &contexts[id]; // Impossible state, synthetic guard input.
    fixture_capture();
    assert(!el0_context_syscall_exit(id, 0));
    fixture_unchanged();
  }
  servicing = NULL;
  cases++;
}

int main(void) {
  // Admission assertions have their own context_admission_test.py entry point.
  const int32_t valid[] = {0, 1, -1, 42, -42, INT32_MAX, INT32_MIN};
  const uint64_t invalid[] = {UINT64_C(0xffffffff), UINT64_C(0x80000000),
      UINT64_C(0xffffffff7fffffff), UINT64_C(0x100000000),
      UINT64_C(0x7fffffffffffffff), UINT64_C(0x8000000000000000),
      UINT64_C(0xfffffffeffffffff)};
  for (unsigned int id = 0; id < 2; id++) {
    for (unsigned int n = 0; n < sizeof(valid) / sizeof(valid[0]); n++) {
      el0_syscall_request_t call = {.operation = SYSCALL_EXIT,
          .arguments = {(uint64_t)(int64_t)valid[n]}};
      result_case(id, true, call, 0, valid[n]);
    }
    // Sweep low bits with independently computed signed expectations.
    for (uint64_t bits = 0; bits <= UINT32_MAX; bits += 1048573) {
      int64_t signed_value = bits <= INT32_MAX ? (int64_t)bits :
          (int64_t)bits - INT64_C(0x100000000);
      el0_syscall_request_t call = {.operation = SYSCALL_EXIT,
          .arguments = {(uint64_t)signed_value}};
      result_case(id, true, call, 0, (int32_t)signed_value);
    }
    for (unsigned int n = 0; n < sizeof(invalid) / sizeof(invalid[0]); n++) {
      el0_syscall_request_t call = {.operation = SYSCALL_EXIT,
          .arguments = {invalid[n]}};
      result_case(id, true, call, SYSCALL_EINVAL, 0);
      result_case(id, false, call, SYSCALL_EACCES, 0);
    }
    for (unsigned int n = 1; n < 6; n++) {
      el0_syscall_request_t call = {.operation = SYSCALL_EXIT};
      call.arguments[n] = UINT64_C(1) << 63;
      result_case(id, true, call, SYSCALL_EINVAL, 0);
      result_case(id, false, call, SYSCALL_EACCES, 0);
    }
    result_case(id, false, (el0_syscall_request_t){
        .operation = SYSCALL_EXIT}, SYSCALL_EACCES, 0);
    ownership(id);
    // Returning rejection, actual synthetic resume, then valid exit.
    el0_syscall_request_t bad = {.operation = SYSCALL_EXIT,
        .arguments = {UINT64_C(0xffffffff)}};
    prepare(id, true, &bad);
    assert(syscall_service(id));
    next_call = (el0_syscall_request_t){.operation = SYSCALL_EXIT,
        .arguments = {UINT64_MAX}};
    assert(syscall_resume(id));
    assert(contexts[id].info.state == EL0_CONTEXT_EXITED);
    assert(contexts[id].info.exit_status == -1);
    assert(!el0_context_get_fault(id, &(el0_context_fault_t){0}));
  }
  // A lost claim after admitted dispatch must take the invariant path.
  el0_syscall_request_t ipc = {.operation = SYSCALL_IPC_CALL};
  prepare(0, true, &ipc);
  expect_panic = break_completion = true;
  if (!setjmp(panic_return)) {
    syscall_service(0);
    assert(0 && "admitted completion failure returned instead of panic");
  }
  expect_panic = break_completion = false;
  assert(el0_context_reset(0) && el0_context_reset(1));
  puts("PASS: admitted completion failure takes kernel invariant path");
  printf("PASS: %u synthetic exit cases; signed domain sweep, malformed bits, "
      "admission precedence, claims, frame/peer retention and restart\n",
      cases);
  return 0;
}
