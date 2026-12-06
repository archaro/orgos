#include "console.h"
#include "console_args.h"
#include "console_commands.h"
#include "el0_diag_support.h"
#include "ipc_internal.h"
#include "ipc_abi.h"
#include "console_abi.h"
#include "ipc_client_diag.h"
#include "kernel_address.h"
#include "string.h"
#include "syscall.h"
#include "syscall_abi.h"
#include "user_memory.h"
#include "application_image.h"
#include "application_diagnostics.h"

extern const char ipc_diag_trap[], ipc_diag_after[], __el0_text_start[];
extern const char syscall_diag_bad_fault[];

// Fixed test-owned page models, never automatic 4 KiB buffers on EL1 SP.
static unsigned char model[EL0_CONTEXT_COUNT][4096], observed[4096];
#if APPLICATION_ACCEPTANCE_DIAGNOSTICS
static unsigned char application_model[EL0_CONTEXT_COUNT][4096];
#endif
static unsigned char payload[IPC_MAX_REQUEST];
static unsigned int checks, failures, cases_run, fixture_calls, fixture_sender;
static bool staging_clean, nested_rejected;
static exception_frame_t peer_frame;
static const char *case_name;
static mmu_info_t kernel_mmu;

enum { OBSERVE_ECHO, ERROR_AFTER_WRITE, OVER_CAPACITY, OVER_MAXIMUM,
  BAD_STATUS, ERROR_LENGTH, INITIALISED_REPLY, ZERO_REPLY, NESTED };
typedef enum {
  REAL_TABLE, FIXTURE_TABLE, DENIED_TABLE, SYSCALL_ROUTE
} route_t;

static void check(bool ok, const char *what, unsigned int id) {
  checks++;
  if (!ok) {
    failures++;
    console_printf("ipc FAIL: case %u, %s, context %u, %s\n",
        cases_run, case_name, id, what);
  }
}

static void idle(void) {
  mmu_info_t now;
  mmu_get_info(&now);
  check(mmu_kernel_valid() && el0_diag_same_mappings(&now, &kernel_mmu),
      "idle TTBR0 and pinned mappings", 0);
}

// Kernel-only fixture. It has no user addresses or context/frame pointers.
// Only the fixed test supplies its descriptor to the checked transport.
static ipc_result_t fixture(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity) {
  fixture_calls++;
  fixture_sender = sender;
  staging_clean &= mmu_current_root() == kernel_mmu.ttbr0 &&
      el0_context_syscall_owned(sender);
  for (size_t i = 0; i < capacity; i++)
    staging_clean &= reply[i] == 0;
  if (operation == OBSERVE_ECHO)
    return ipc_echo(sender, IPC_ECHO, request, length, reply, capacity);
  if (operation == INITIALISED_REPLY) {
    reply[0] = 0x8e; // The next two returned bytes must come from zeroing.
    return (ipc_result_t){SYSCALL_OK, 3};
  }
  memset(reply, 0xdc, capacity);
  switch (operation) {
    case ERROR_AFTER_WRITE: return (ipc_result_t){SYSCALL_EINVAL, 0};
    case OVER_CAPACITY: return (ipc_result_t){SYSCALL_OK, capacity + 1};
    case OVER_MAXIMUM: return (ipc_result_t){SYSCALL_OK, IPC_MAX_REPLY + 1};
    case BAD_STATUS: return (ipc_result_t){7, 0};
    case ERROR_LENGTH: return (ipc_result_t){SYSCALL_EINVAL, 1};
    case ZERO_REPLY: return (ipc_result_t){SYSCALL_OK, 0};
    case NESTED: {
      uint64_t args[6] = {IPC_ENDPOINT_ECHO, IPC_ECHO, 0, 0, 0, 0};
      ipc_outcome_t nested;
      nested_rejected = ipc_transfer(sender, args, ipc_endpoints,
          ipc_endpoint_count, &nested) &&
          nested.invariant == IPC_INVARIANT_NESTED && !nested.invocations;
      return (ipc_result_t){SYSCALL_OK, 0};
    }
    default: return (ipc_result_t){SYSCALL_ENOSYS, 0};
  }
}

static const ipc_endpoint_t fixtures[] = {{IPC_ENDPOINT_ECHO, 3, fixture}};
static const ipc_endpoint_t denied[] = {{IPC_ENDPOINT_ECHO, 0, fixture}};

static bool reset(void) {
  bool ok = true;
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    if (el0_context_syscall_owned(id))
      check(el0_context_syscall_complete(id, SYSCALL_EINVAL, 0),
          "release test-owned claim", id);
    bool done = el0_context_reset(id);
    check(done, "reset test-owned context", id);
    ok &= done;
  }
  return ok;
}

static bool start(unsigned int id, const uint64_t args[6], const char *pc) {
  exception_frame_t initial = {.elr = (uintptr_t)pc, .sp = EL0_STACK_TOP,
    .sp_el0 = EL0_STACK_TOP, .spsr = 0xa0000000ULL};
  initial.x[8] = SYSCALL_IPC_CALL;
  memcpy(initial.x, args, 6 * sizeof(args[0]));
  bool ok = el0_context_start(id, &initial);
  check(ok, "start dedicated trap context", id);
  return ok;
}

static bool prepare(unsigned int caller, const uint64_t args[6]) {
  if (!reset())
    return false;
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    if (!start(id, args, ipc_diag_trap))
      return false;
    for (size_t i = 0; i < sizeof(model[id]); i++)
      model[id][i] = i % 7 == 0 ? 0 :
          (unsigned char)(0x31U + id * 0x55U + i * 17U + (i >> 8));
    check(user_memory_copy_to(id, EL0_STACK_VA, model[id], sizeof(model[id])),
        "seed test-owned page through user-memory API", id);
  }
  // This tiny program uses no user stack data, and is never resumed after
  // the test. Its only purpose is real suspension/foreground ownership.
  bool ok = el0_context_resume(caller);
  check(ok, "real EL0 trap setup", caller);
  el0_context_info_t info;
  el0_context_get_info(caller, &info);
  ok &= info.state == EL0_CONTEXT_SYSCALL && info.kernel_failures == 0 &&
      info.address_space_ok && info.stack_mapping.valid;
  check(ok, "pending production request and trusted kernel return", caller);
  idle();
  return ok;
}

static void pages(void) {
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    check(user_memory_copy_from(id, observed, EL0_STACK_VA,
        sizeof(observed)), "read full caller/peer page", id);
    check(memcmp(model[id], observed, sizeof(observed)) == 0,
        "exact reply, guards, unused capacity and peer preserved", id);
  }
  idle();
}

static void run(const char *name, unsigned int caller, const uint64_t args[6],
    int64_t status, uint64_t length, unsigned int invocations, route_t route,
    ipc_invariant_t invariant) {
  case_name = name;
  cases_run++;
  if (!prepare(caller, args))
    return;
  fixture_calls = 0;
  fixture_sender = UINT32_MAX;
  staging_clean = true;
  nested_rejected = false;
  exception_frame_t before, after;
  el0_context_get_frame(caller, &before);
  el0_context_get_frame(1U - caller, &peer_frame);
  if (status == SYSCALL_OK && invariant == IPC_INVARIANT_NONE && length) {
    if (route == FIXTURE_TABLE && args[1] == INITIALISED_REPLY) {
      memset(payload, 0, (size_t)length);
      payload[0] = 0x8e;
    } else {
      memcpy(payload, model[caller] + (args[2] - EL0_STACK_VA),
          (size_t)length);
    }
    memcpy(model[caller] + (args[4] - EL0_STACK_VA), payload, (size_t)length);
  }
  if (route == SYSCALL_ROUTE) {
    check(syscall_service(caller), "production syscall IPC dispatch", caller);
  } else {
    el0_syscall_request_t call;
    bool claimed = el0_context_syscall_begin(caller, &call);
    check(claimed, "claim real captured request", caller);
    if (!claimed)
      return;
    ipc_outcome_t outcome;
    const ipc_endpoint_t *table = route == REAL_TABLE ? ipc_endpoints :
        route == FIXTURE_TABLE ? fixtures : denied;
    size_t count = route == REAL_TABLE ? ipc_endpoint_count : 1;
    bool done = ipc_transfer(caller, call.arguments, table, count, &outcome);
    check(done, "checked production transport core", caller);
    if (!done)
      return;
    check(outcome.invariant == invariant, "expected invariant observation",
        caller);
    check(outcome.invocations == invocations, "actual dispatch count", caller);
    if (invariant == IPC_INVARIANT_NONE) {
      check(outcome.result.status == status && outcome.result.length == length,
          "exact transport status/reply length", caller);
    } else {
      check(outcome.result.length == 0, "no result length on invariant",
          caller);
    }
    if (route != REAL_TABLE) {
      check(fixture_calls == invocations, "fixture handler invocation count",
          caller);
      if (invocations)
        check(fixture_sender == caller && staging_clean,
            "trusted sender and initialized reply staging", caller);
      if (args[1] == NESTED && invocations)
        check(nested_rejected, "nested IPC rejected without dispatch", caller);
    }
    // Malformed fixture results are observed without invoking the fatal
    // production wrapper. No invented ABI error is claimed for an invariant.
    check(el0_context_syscall_complete(caller,
        invariant == IPC_INVARIANT_NONE ? outcome.result.status :
        SYSCALL_EINVAL, invariant == IPC_INVARIANT_NONE ?
        outcome.result.length : 0), "complete exactly one owned request",
        caller);
  }
  el0_context_get_frame(caller, &after);
  before.x[0] = (uint64_t)(invariant == IPC_INVARIANT_NONE ? status :
      (int64_t)SYSCALL_EINVAL);
  before.x[1] = invariant == IPC_INVARIANT_NONE ? length : 0;
  check(memcmp(&before, &after, sizeof(before)) == 0,
      "controlled completion changes only x0/x1", caller);
  el0_context_info_t info, peer;
  el0_context_get_info(caller, &info);
  el0_context_get_info(1U - caller, &peer);
  check(info.state == EL0_CONTEXT_YIELDED && !info.yields && !info.result &&
      peer.state == EL0_CONTEXT_READY && !peer.resumptions &&
      !el0_context_syscall_owned(caller), "completion and peer lifecycle",
      caller);
  el0_context_get_frame(1U - caller, &after);
  check(memcmp(&peer_frame, &after, sizeof(after)) == 0,
      "peer saved state unchanged", caller);
  check(!el0_context_syscall_complete(caller, SYSCALL_OK, 1),
      "duplicate completion rejected", caller);
  pages();
}

static void echo_cases(unsigned int id) {
  const struct { size_t request, length, reply, capacity; } cases[] = {
    {17, 1, 1025, 1}, {17, 37, 1025, 37}, {17, 7, 1025, 32},
    {17, 256, 2047, 256}, {0, 0, 0, 0}, {0, 0, 1025, 32},
    {33, 37, 33, 37}, {33, 37, 38, 50}, {38, 37, 33, 50},
    {1, 13, 513, 17}, {0, 1, 4095, 1}, {4095, 1, 0, 1}
  };
  for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
    uint64_t args[6] = {IPC_ENDPOINT_ECHO, IPC_ECHO,
      cases[i].length ? EL0_STACK_VA + cases[i].request : 0, cases[i].length,
      cases[i].capacity ? EL0_STACK_VA + cases[i].reply : 0,
      cases[i].capacity};
    run("echo/overlap/empty/bounds", id, args, SYSCALL_OK, cases[i].length,
        1, REAL_TABLE, IPC_INVARIANT_NONE);
  }
  uint64_t args[6] = {IPC_ENDPOINT_ECHO, IPC_ECHO, EL0_STACK_VA + 17, 37,
    EL0_STACK_VA + 1025, 64};
  run("real syscall route", id, args, SYSCALL_OK, 37, 1, SYSCALL_ROUTE,
      IPC_INVARIANT_NONE);
}

static void arguments(unsigned int id) {
  uint64_t args[6] = {IPC_ENDPOINT_ECHO, IPC_ECHO, EL0_STACK_VA + 17, 8,
    EL0_STACK_VA + 1025, 8};
  // Private fixture table still contains only echo; use unassigned IDs.
  const uint64_t bad_ids[] = {0, 3, UINT64_MAX,
    (1ULL << 32) | IPC_ENDPOINT_ECHO};
  for (size_t i = 0; i < sizeof(bad_ids) / sizeof(bad_ids[0]); i++) {
    args[0] = bad_ids[i];
    run("unknown/reserved/full-width endpoint", id, args, SYSCALL_ENOENT,
        0, 0, FIXTURE_TABLE, IPC_INVARIANT_NONE);
  }
  args[0] = IPC_ENDPOINT_ECHO;
  const uint64_t bad_ops[] = {1, UINT64_MAX, 1ULL << 32};
  for (size_t i = 0; i < sizeof(bad_ops) / sizeof(bad_ops[0]); i++) {
    args[1] = bad_ops[i];
    run("unsupported full-width operation", id, args, SYSCALL_ENOSYS, 0, 1,
        REAL_TABLE, IPC_INVARIANT_NONE);
  }
  args[1] = IPC_ECHO;
  run("endpoint admission denied", id, args, SYSCALL_EACCES, 0, 0,
      DENIED_TABLE, IPC_INVARIANT_NONE);
  const uint64_t sizes[] = {257, UINT64_MAX, (1ULL << 32) | 8};
  for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
    args[3] = sizes[i];
    run("oversized request", id, args, SYSCALL_EMSGSIZE, 0, 0, FIXTURE_TABLE,
        IPC_INVARIANT_NONE);
    args[3] = 8;
    args[5] = sizes[i];
    run("oversized reply capacity", id, args, SYSCALL_EMSGSIZE, 0, 0,
        FIXTURE_TABLE, IPC_INVARIANT_NONE);
    args[5] = 8;
  }
  args[3] = 0;
  run("nonzero empty request address", id, args, SYSCALL_EINVAL, 0, 0,
      FIXTURE_TABLE, IPC_INVARIANT_NONE);
  args[3] = 8;
  args[5] = 0;
  run("nonzero empty reply address", id, args, SYSCALL_EINVAL, 0, 0,
      FIXTURE_TABLE, IPC_INVARIANT_NONE);
  args[4] = 0;
  run("no reply capacity for request", id, args, SYSCALL_ENOBUFS, 0, 1,
      REAL_TABLE, IPC_INVARIANT_NONE);
  args[4] = EL0_STACK_VA + 1025;
  args[5] = 7;
  run("capacity one byte short", id, args, SYSCALL_ENOBUFS, 0, 1, REAL_TABLE,
      IPC_INVARIANT_NONE);
  args[0] = 0;
  args[3] = UINT64_MAX;
  args[5] = 0;
  run("sizes before empty convention/endpoint", id, args, SYSCALL_EMSGSIZE,
      0, 0, FIXTURE_TABLE, IPC_INVARIANT_NONE);
  args[3] = 0;
  run("empty convention before endpoint", id, args, SYSCALL_EINVAL, 0, 0,
      FIXTURE_TABLE, IPC_INVARIANT_NONE);
  args[3] = 8;
  args[5] = 8;
  args[2] = UINT64_MAX;
  run("endpoint before buffers", id, args, SYSCALL_ENOENT, 0, 0,
      FIXTURE_TABLE, IPC_INVARIANT_NONE);
  args[0] = IPC_ENDPOINT_ECHO;
  run("admission before buffers", id, args, SYSCALL_EACCES, 0, 0,
      DENIED_TABLE, IPC_INVARIANT_NONE);
}

static void invalid_memory(unsigned int id) {
  const uint64_t addresses[] = {0, EL0_STACK_VA - 1, EL0_STACK_TOP - 4,
    EL0_STACK_TOP, UINT64_MAX - 3, (uintptr_t)__el0_text_start,
    el0_stack_physical(id), el0_stack_physical(1U - id),
    (uintptr_t)model, 0x80000, 0xfe000000, KERNEL_BASE + 0xfe000000,
    0x600000000,
    EL0_STACK_TOP + 4096};
  for (size_t i = 0; i < sizeof(addresses) / sizeof(addresses[0]); i++) {
    uint64_t args[6] = {IPC_ENDPOINT_ECHO, IPC_ECHO, addresses[i], 8,
      EL0_STACK_VA + 1025, 8};
    run("invalid request extent", id, args, SYSCALL_EFAULT, 0, 0,
        FIXTURE_TABLE, IPC_INVARIANT_NONE);
    args[2] = EL0_STACK_VA + 17;
    args[4] = addresses[i];
    run("invalid reply capacity extent", id, args, SYSCALL_EFAULT, 0, 0,
        FIXTURE_TABLE, IPC_INVARIANT_NONE);
  }
  uint64_t args[6] = {IPC_ENDPOINT_ECHO, IPC_ECHO, EL0_STACK_VA + 17, 1,
    EL0_STACK_TOP - 1, 2};
  run("validate full capacity, not actual reply", id, args, SYSCALL_EFAULT,
      0, 0, FIXTURE_TABLE, IPC_INVARIANT_NONE);
  args[2] = args[3] = 0;
  run("validate capacity even for empty reply", id, args, SYSCALL_EFAULT,
      0, 0, FIXTURE_TABLE, IPC_INVARIANT_NONE);
}

static void confidentiality(unsigned int id) {
  const struct { uint64_t op, cap, length; int64_t status;
    ipc_invariant_t invariant; } cases[] = {
    {OBSERVE_ECHO, 256, 64, SYSCALL_OK, IPC_INVARIANT_NONE},
    {ERROR_AFTER_WRITE, 32, 0, SYSCALL_EINVAL, IPC_INVARIANT_NONE},
    {OVER_CAPACITY, 8, 0, SYSCALL_OK, IPC_INVARIANT_LENGTH},
    {OVER_MAXIMUM, 256, 0, SYSCALL_OK, IPC_INVARIANT_LENGTH},
    {BAD_STATUS, 32, 0, SYSCALL_OK, IPC_INVARIANT_STATUS},
    {ERROR_LENGTH, 32, 0, SYSCALL_OK, IPC_INVARIANT_LENGTH},
    {INITIALISED_REPLY, 32, 3, SYSCALL_OK, IPC_INVARIANT_NONE},
    {OBSERVE_ECHO, 8, 1, SYSCALL_OK, IPC_INVARIANT_NONE},
    {ZERO_REPLY, 32, 0, SYSCALL_OK, IPC_INVARIANT_NONE},
    {NESTED, 32, 0, SYSCALL_OK, IPC_INVARIANT_NONE}
  };
  for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
    uint64_t args[6] = {IPC_ENDPOINT_ECHO, cases[i].op, EL0_STACK_VA + 17,
      cases[i].op == OBSERVE_ECHO ? cases[i].length : 8,
      EL0_STACK_VA + 1025, cases[i].cap};
    run("staging confidentiality/invariants", id, args, cases[i].status,
        cases[i].length, 1, FIXTURE_TABLE, cases[i].invariant);
  }
}

static void reject_owner(unsigned int id, const uint64_t args[6]) {
  ipc_result_t result = {123, 456};
  check(!ipc_call(id, args, &result), "reject missing/wrong service claim",
      id);
  check(result.status == 123 && result.length == 456,
      "rejected transport leaves kernel output untouched", id);
  idle();
}

static void ownership(void) {
  case_name = "ownership/reset/reuse";
  uint64_t args[6] = {IPC_ENDPOINT_ECHO, IPC_ECHO, EL0_STACK_VA + 17, 8,
    EL0_STACK_VA + 1025, 8};
  if (!reset())
    return;
  reject_owner(0, args);
  reject_owner(1, args);
  reject_owner(EL0_CONTEXT_COUNT, args);
  reject_owner(UINT32_MAX, args);
  if (!prepare(0, args))
    return;
  reject_owner(0, args); // Pending, unclaimed.
  reject_owner(1, args); // READY.
  el0_syscall_request_t call;
  bool claimed = el0_context_syscall_begin(0, &call);
  check(claimed, "claim caller 0", 0);
  if (!claimed)
    return;
  reject_owner(1, args); // Request claimed for another context.
  pages();
  check(el0_context_syscall_complete(0, SYSCALL_EINVAL, 0),
      "finish owned synthetic request", 0);
  reject_owner(0, args); // Already completed.
  pages();
  if (!reset() || !start(0, args, syscall_diag_bad_fault))
    return;
  check(el0_context_resume(0), "contained fault setup", 0);
  el0_context_info_t info;
  el0_context_get_info(0, &info);
  check(info.state == EL0_CONTEXT_FAULTED, "faulted ownership fixture", 0);
  reject_owner(0, args);
  if (!reset())
    return;
  reject_owner(0, args);
  // A fresh real call proves reset/reuse did not retain a service claim.
  run("reuse through syscall route", 0, args, SYSCALL_OK, 8, 1,
      SYSCALL_ROUTE, IPC_INVARIANT_NONE);
}

// A genuine APPLICATION NOP establishes the existing service claim. Only
// test arguments are synthetic: no saved frame or ownership is fabricated.
#if APPLICATION_ACCEPTANCE_DIAGNOSTICS
static bool prepare_application(unsigned int caller, const uint64_t args[6],
    bool diagnostic) {
  if (!reset())
    return false;
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    bool ok = diagnostic ? start(id, args, ipc_diag_trap) :
        el0_context_start_application(id);
    check(ok, "admit application-buffer test instance", id);
    if (!ok)
      return false;
  }
  if (!el0_context_resume(caller)) {
    check(false, "genuine application NOP suspension", caller);
    return false;
  }
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    for (size_t i = 0; i < sizeof(model[id]); i++) {
      model[id][i] = (unsigned char)(0x37U + id * 71U + i * 17U);
      application_model[id][i] = (unsigned char)(0x59U + id * 83U + i * 13U);
    }
    check(user_memory_copy_to(id, EL0_STACK_VA, model[id], sizeof(model[id])),
        "seed application test stack", id);
    if (diagnostic) {
      // A diagnostic cannot seed/read data through controlled copies.
      memcpy(application_model[id], application_data_backing(id),
             sizeof(application_model[id]));
    } else {
      check(user_memory_copy_to(id, application_image.writable.start,
          application_model[id], sizeof(application_model[id])),
          "seed distinct application data through copy API", id);
    }
  }
  return true; // These overwritten stacks are never resumed.
}

static const unsigned char *application_source(unsigned int id, vaddr_t va) {
  if (va >= application_image.constants.start &&
      va < application_image.constants.end)
    return application_image.constants.backing +
        (size_t)(va - application_image.constants.start);
  if (va >= application_image.writable.start &&
      va < application_image.writable.end)
    return application_model[id] + (size_t)(va - application_image.writable.start);
  return model[id] + (size_t)(va - EL0_STACK_VA);
}

static void application_case(const char *name, unsigned int caller,
    vaddr_t request, size_t length, vaddr_t reply, size_t capacity,
    int64_t status, unsigned int invocations, bool failing_fixture,
    bool diagnostic) {
  case_name = name;
  cases_run++;
  uint64_t args[] = {IPC_ENDPOINT_ECHO,
      failing_fixture ? ERROR_AFTER_WRITE : IPC_ECHO,
      request, length, reply, capacity};
  if (!prepare_application(caller, args, diagnostic))
    return;
  el0_context_info_t saved[EL0_CONTEXT_COUNT];
  exception_frame_t frame, peer;
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++)
    el0_context_get_info(id, &saved[id]);
  el0_context_get_frame(caller, &frame);
  el0_context_get_frame(1U - caller, &peer);
  el0_syscall_request_t call;
  bool claimed = el0_context_syscall_begin(caller, &call);
  check(claimed, "claim genuine suspended context", caller);
  if (!claimed)
    return;
  check(call.operation == (diagnostic ? SYSCALL_IPC_CALL : SYSCALL_NOP),
        "actual captured operation; synthetic IPC arguments follow", caller);
  if (status == SYSCALL_OK && length) {
    // Independent oracle stages the original complete request before
    // changing its overlapping expected reply destination.
    memcpy(payload, application_source(caller, request), length);
    unsigned char *destination = reply >= application_image.writable.start &&
        reply < application_image.writable.end ?
        application_model[caller] +
            (size_t)(reply - application_image.writable.start) :
        model[caller] + (size_t)(reply - EL0_STACK_VA);
    memcpy(destination, payload, length);
  }
  fixture_calls = 0;
  staging_clean = true;
  ipc_outcome_t outcome;
  bool transferred = ipc_transfer(caller, args,
      failing_fixture ? fixtures : ipc_endpoints,
      failing_fixture ? 1 : ipc_endpoint_count, &outcome);
  check(transferred && outcome.invariant == IPC_INVARIANT_NONE &&
        outcome.result.status == status &&
        outcome.result.length == (status == SYSCALL_OK ? length : 0) &&
        outcome.invocations == invocations,
        "application-buffer status, length and exact dispatch count", caller);
  if (failing_fixture)
    check(fixture_calls == invocations && fixture_sender == caller &&
          staging_clean,
          "handler failure publishes no staged reply", caller);
  pages();
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    if (diagnostic) {
      check(memcmp(application_model[id], application_data_backing(id),
          sizeof(observed)) == 0, "diagnostic data oracle unchanged", id);
    } else {
      check(user_memory_copy_from(id, observed, application_image.writable.start,
          sizeof(observed)) && memcmp(observed, application_model[id],
          sizeof(observed)) == 0, "whole data/guards/peer exact", id);
    }
    el0_context_info_t now;
    el0_context_get_info(id, &now);
    check(el0_diag_same_context(&saved[id], &now),
          "transport does not mutate lifecycle/identity", id);
  }
  exception_frame_t after;
  el0_context_get_frame(1U - caller, &after);
  check(memcmp(&peer, &after, sizeof(peer)) == 0, "peer frame intact", caller);
  el0_context_get_frame(caller, &after);
  check(memcmp(&frame, &after, sizeof(frame)) == 0,
        "transport leaves pending frame intact", caller);
  check(el0_context_syscall_complete(caller,
      transferred ? outcome.result.status : SYSCALL_EINVAL,
      transferred ? outcome.result.length : 0), "finish test-owned claim",
      caller);
  idle();
}

static void application_buffers(unsigned int id) {
  const application_image_t *a = &application_image;
  vaddr_t data = a->writable.start, stack = EL0_STACK_VA;
  size_t constants = (size_t)(a->constants.end - a->constants.start);
  if (constants > IPC_MAX_REQUEST)
    constants = IPC_MAX_REQUEST;
  application_case("constants to data", id, a->constants.start, constants,
      data + 128, IPC_MAX_REPLY, SYSCALL_OK, 1, false, false);
  application_case("constants to stack", id, a->constants.start, constants,
      stack + 128, IPC_MAX_REPLY, SYSCALL_OK, 1, false, false);
  application_case("data to stack", id, data + 17, 37,
      stack + 128, 64, SYSCALL_OK, 1, false, false);
  application_case("data overlap forwards", id, data + 17, 37,
      data + 22, 64, SYSCALL_OK, 1, false, false);
  application_case("data overlap backwards", id, data + 22, 37,
      data + 17, 64, SYSCALL_OK, 1, false, false);
  application_case("data exact overlap", id, data + 17, 37,
      data + 17, 37, SYSCALL_OK, 1, false, false);
  application_case("application endpoint failure", id, data + 17, 13,
      data + 128, 32, SYSCALL_EINVAL, 1, true, false);
  const struct { vaddr_t request, reply; size_t length, capacity; } bad[] = {
    {data, a->constants.start, 1, 1},
    {data, a->text.start, 1, 1},
    {a->text.start, data, 1, 1},
    {(uintptr_t)__el0_text_start, data, 1, 1},
    {a->constants.end - 1, data, 2, 2},
    {a->constants.end, data, 1, 1},
    {a->writable.end - 1, data, 2, 2},
    {data, a->writable.end - 1, 1, 2}, // Actual reply fits; capacity does not.
    {data, EL0_STACK_TOP - 1, 1, 2},
    {application_data_physical(id), data, 1, 1},
    {data, application_data_physical(1U - id), 1, 1},
    {el0_stack_physical(1U - id), data, 1, 1}
  };
  for (unsigned int n = 0; n < sizeof(bad) / sizeof(bad[0]); n++)
    application_case("application invalid extent", id,
        bad[n].request, bad[n].length, bad[n].reply, bad[n].capacity,
        SYSCALL_EFAULT, 0, false, false);
  application_case("diagnostic constants request", id, a->constants.start, 1,
      stack, 1, SYSCALL_EFAULT, 0, false, true);
  application_case("diagnostic data request", id, data, 1,
      stack, 1, SYSCALL_EFAULT, 0, false, true);
}

// Real application NOP claim; synthetic EL1 console arguments. There is no
// terminal grant here: validate buffers before denying resource authority.
static void console_denied(unsigned int id) {
  uint64_t args[6] = {IPC_ENDPOINT_CONSOLE, IPC_CONSOLE_READ, 0, 0,
    application_image.writable.start + 128, 8};
  if (!prepare_application(id, args, false))
    return;
  el0_syscall_request_t call;
  if (!el0_context_syscall_begin(id, &call)) {
    check(false, "console denial genuine NOP claim", id);
    return;
  }
  check(call.operation == SYSCALL_NOP, "console synthetic arguments", id);
  el0_context_info_t peer;
  exception_frame_t peer_saved;
  el0_context_get_info(1U - id, &peer);
  el0_context_get_frame(1U - id, &peer_saved);
  for (unsigned int n = 0; n < 4; n++) {
    args[1] = n ? UINT64_MAX : IPC_CONSOLE_READ;
    args[4] = n == 2 ? application_image.constants.start :
        application_image.writable.start + 128;
    args[2] = n == 3 ? application_image.text.start : 0;
    args[3] = n == 3 ? 1 : 0;
    ipc_outcome_t outcome;
    bool ok = ipc_transfer(id, args, ipc_endpoints, ipc_endpoint_count,
        &outcome);
    check(ok && outcome.invariant == IPC_INVARIANT_NONE &&
        outcome.result.status == (n < 2 ? SYSCALL_EACCES : SYSCALL_EFAULT) &&
        !outcome.result.length && outcome.invocations == (n < 2 ? 1U : 0U),
        "console buffers before authority before operation", id);
    pages();
    for (unsigned int p = 0; p < EL0_CONTEXT_COUNT; p++)
      check(user_memory_copy_from(p, observed, application_image.writable.start,
          sizeof(observed)) && !memcmp(observed, application_model[p],
          sizeof(observed)), "console denied data/peer unchanged", p);
  }
  check(el0_context_syscall_complete(id, SYSCALL_OK, 0),
      "release console test claim", id);
  el0_context_info_t after;
  exception_frame_t frame;
  check(el0_context_get_info(1U - id, &after) &&
      el0_diag_same_context(&peer, &after) &&
      el0_context_get_frame(1U - id, &frame) &&
      !memcmp(&frame, &peer_saved, sizeof(frame)), "console peer retained", id);
}

#endif

void cmd_ipc(const char *args) {
  if (console_arg_command(&args, "integration")) {
    ipc_client_integration();
    return;
  }
  if (!console_arg_command(&args, "test")) {
    console_puts("Usage: ipc test | integration\n");
    return;
  }
  const mmu_address_space_t *kernel = mmu_kernel_address_space();
  if (!el0_diag_idle_ready()) {
    console_puts("IPC test refused: require idle kernel mappings.\n");
    return;
  }
  if (!el0_diag_contexts_empty()) {
    console_puts("IPC test refused: both contexts must be EMPTY; "
        "reset workloads explicitly.\n");
    return;
  }
  checks = failures = cases_run = 0;
  mmu_get_info(&kernel_mmu);
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    echo_cases(id);
    arguments(id);
    invalid_memory(id);
    confidentiality(id);
  }
  ownership();
#if APPLICATION_ACCEPTANCE_DIAGNOSTICS
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    application_buffers(id);
    console_denied(id);
  }
#else
  console_puts("Application-buffer IPC: UNAVAILABLE (acceptance contract).\n");
#endif
  case_name = "cleanup";
  idle();
  if (mmu_current_root() != kernel->root_physical)
    check(mmu_restore_kernel_space(), "recover idle root after failure", 0);
  reset();
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    el0_context_info_t info;
    check(el0_context_get_info(id, &info) && info.state == EL0_CONTEXT_EMPTY &&
        !el0_context_syscall_owned(id), "EMPTY, no remaining service claim",
        id);
  }
  console_puts("Real EL0 traps establish ownership; transport assertions "
      "run in EL1. Client reply observation is not tested.\n"
#if APPLICATION_ACCEPTANCE_DIAGNOSTICS
      "Application buffer cases: genuine NOP claims, synthetic EL1 IPC "
      "arguments; no application-originated IPC claimed.\n"
#endif
      "RUNNING/active transitions and post-validation copy failures: "
      "source-inspected only.\n");
  console_printf("IPC transport "
#if !APPLICATION_ACCEPTANCE_DIAGNOSTICS
      "generic "
#endif
      "test: %s (%u cases, %u checks, %u failures)\n",
      failures ? "FAIL" : "PASS", cases_run, checks, failures);
}
