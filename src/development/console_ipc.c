#include "execution_watchdog_diag.h"
#include "development.h"
#include "el0_diag_owner.h"
#include "process_limits.h"
#include "console_output.h"
#include "development_procedures.h"
#include "el0_diag_support.h"
#include "ipc_internal.h"
#include "ipc_abi.h"
#include "console_abi.h"
#include "ipc_client_diag.h"
#include "kernel_address.h"
#include "string.h"
#include "../syscall.h"
#include "syscall_abi.h"
#include "user_memory.h"
#include "application_image.h"
#include "time_abi.h"
#include "timer.h"
#include "midi_abi.h"
#include "midi_output.h"
#include "xhci.h"
#include "terminal.h"
#include "usb.h"
#include "usb_enumerate.h"
#include "usb_abi.h"
#include "application_authority.h"
#include "memory_abi.h"
#include "system_abi.h"
#include "system_information.h"
#include "system_authority.h"
#include "system_control.h"
#include "cache.h"
#include "memory_information.h"
#include "startup_observations.h"
#include "page.h"
#include "physmem.h"

extern const char ipc_diag_trap[], ipc_diag_after[], __el0_text_start[];
extern const char syscall_diag_bad_fault[];

// Fixed test-owned page models, never automatic 4 KiB buffers on EL1 SP.
static unsigned char model[EL0_CONTEXT_COUNT][4096], observed[4096];
static unsigned char payload[IPC_MAX_REQUEST];
static unsigned int checks, failures, cases_run, fixture_calls, fixture_sender;
static bool staging_clean, nested_rejected;
static bool policy_exercised;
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

static const ipc_endpoint_t fixtures[] = {{IPC_ENDPOINT_ECHO, true, fixture}};
static const ipc_endpoint_t denied[] = {{IPC_ENDPOINT_ECHO, false, fixture}};

static bool reset(void) {
  bool ok = true;
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    if (el0_context_associated(diagnostic_reference(id)) &&
        el0_context_syscall_owned(id))
      check(el0_context_syscall_complete(id, SYSCALL_EINVAL, 0),
          "release test-owned claim", id);
    bool done = diagnostic_retire(id);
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
  bool ok = (el0_context_create_diagnostic(id,development_application(), &initial,
      diagnostic_created(id)) == PROCESS_OK);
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
  bool ok = el0_context_resume(diagnostic_reference(caller));
  check(ok, "real EL0 trap setup", caller);
  el0_context_info_t info;
  el0_context_get_info(caller, &info);
  ok &= info.state == EL0_CONTEXT_SYSCALL && info.kernel_failures == 0 &&
      el0_context_info_switch_valid(&info) && info.stack_mapping.valid;
  check(ok, "pending production request and trusted kernel return", caller);
  idle();
  return ok;
}

static void pages(void) {
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    if (!el0_context_associated(diagnostic_reference(id))) continue;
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
  el0_context_get_frame((caller ? 0U : 1U), &peer_frame);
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
    check(syscall_service(diagnostic_reference(caller)),
        "production syscall IPC dispatch", caller);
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
  el0_context_get_info((caller ? 0U : 1U), &peer);
  check(info.state == EL0_CONTEXT_YIELDED && !info.yields && !info.result &&
      peer.state == EL0_CONTEXT_READY && !peer.resumptions &&
      !el0_context_syscall_owned(caller), "completion and peer lifecycle",
      caller);
  el0_context_get_frame((caller ? 0U : 1U), &after);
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
  // These IDs are absent from the private echo-only fixture table.
  // Endpoint 3 exists in production: this also checks table independence.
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
    el0_context_slot_space(id)->stack.physical.start,
        (el0_context_slot_space((id ? 0U : 1U)) ?
         el0_context_slot_space((id ? 0U : 1U))->stack.physical.start : 0),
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
  check(el0_context_resume(diagnostic_reference(0)), "contained fault setup",
      0);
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

static bool same_usb_status(const usb_auto_enum_info_t *a,
    const usb_auto_enum_info_t *b) {
  return a->enabled == b->enabled && a->pending == b->pending &&
      a->last_result_valid == b->last_result_valid &&
      a->attempts == b->attempts && a->successes == b->successes &&
      a->failures == b->failures && a->last_result == b->last_result;
}

// Independent oracle: literal wire assignments, not the endpoint translator.
static uint32_t usb_wire_result(uint32_t result) {
  static const struct {
    usb_enum_result_t internal;
    uint32_t wire;
  } codes[] = {
    {USB_ENUM_OK, 0}, {USB_ENUM_NOT_READY, 1},
    {USB_ENUM_ALREADY_ATTEMPTED, 2}, {USB_ENUM_PORT_FAILED, 6},
    {USB_ENUM_DEVICE_NOT_FOUND, 7}, {USB_ENUM_UNSUPPORTED_SPEED, 9},
    {USB_ENUM_RESET_FAILED, 10}, {USB_ENUM_SLOT_FAILED, 11},
    {USB_ENUM_PREPARE_FAILED, 12}, {USB_ENUM_ADDRESS_FAILED, 13},
    {USB_ENUM_DESCRIPTOR_FAILED, 14}, {USB_ENUM_MPS_FAILED, 15},
    {USB_ENUM_CONFIG_FAILED, 16}, {USB_ENUM_PARSE_FAILED, 17},
    {USB_ENUM_SET_CONFIG_FAILED, 18}, {USB_ENUM_VERIFY_CONFIG_FAILED, 19},
    {USB_ENUM_BULK_CONFIG_FAILED, 20}, {USB_ENUM_SET_INTERFACE_FAILED, 21},
    {USB_ENUM_MIDI_QUIRK_FAILED, 22}, {USB_ENUM_DEBOUNCE_FAILED, 23}
  };
  for (size_t i = 0; i < sizeof(codes) / sizeof(codes[0]); i++)
    if (result == (uint32_t)codes[i].internal)
      return codes[i].wire;
  return UINT32_MAX;
}

static uint32_t usb_wire_u32(const unsigned char *bytes) {
  uint32_t value = 0;
  for (unsigned int n = 4; n; n--)
    value = value * 256U + bytes[n - 1];
  return value;
}

static void check_usb_reply(unsigned int id,
    const usb_auto_enum_info_t *info) {
  const unsigned char *bytes = observed + 1025;
  check(bytes[0] == (info->enabled ? 1 : 0) &&
      bytes[1] == (info->pending ? 1 : 0) &&
      bytes[2] == (info->last_result_valid ? 1 : 0) && bytes[3] == 0,
      "canonical USB flags and reserved byte", id);
  check(usb_wire_u32(bytes + 4) == info->attempts &&
      usb_wire_u32(bytes + 8) == info->successes &&
      usb_wire_u32(bytes + 12) == info->failures &&
      usb_wire_u32(bytes + 16) == (info->last_result_valid ?
          usb_wire_result(info->last_result) : 0),
      "USB counters and translated result match authoritative snapshot", id);
}

static void service_cases(unsigned int id, uint64_t endpoint) {
  bool usb = endpoint == IPC_ENDPOINT_USB;
  uint64_t args[6] = {endpoint, 0, 0, 0,
    EL0_STACK_VA + 1025, usb ? 20U : 8U};
  run(usb ? "USB denies DIAGNOSTIC" : "time denies DIAGNOSTIC",
      id, args, SYSCALL_EACCES, 0, 1,
      REAL_TABLE, IPC_INVARIANT_NONE);
  args[1] = UINT64_MAX;
  run("service eligibility before operation", id, args, SYSCALL_EACCES, 0, 1,
      REAL_TABLE, IPC_INVARIANT_NONE);
  args[1] = 0; // Both observation operations use zero.
  args[2] = EL0_STACK_VA + 17;
  args[3] = 1;
  args[4] = args[5] = 0;
  run("service eligibility before payload/capacity", id, args,
      SYSCALL_EACCES, 0, 1, REAL_TABLE, IPC_INVARIANT_NONE);

  case_name = usb ? "USB APPLICATION wire contract" :
      "time APPLICATION wire contract";
  if (!reset())
    return;
  unsigned int peer_id = (id ? 0U : 1U);
  if (!start(peer_id, args, ipc_diag_trap))
    return;
  memset(model[peer_id], 0x5b, sizeof(model[peer_id]));
  check(user_memory_copy_to(peer_id, EL0_STACK_VA, model[peer_id],
      sizeof(model[peer_id])), "seed peer guards", id);
  bool admitted = (el0_context_create_fatal_application(id,development_application(),
      diagnostic_created(id)) == PROCESS_OK &&
      el0_context_launch(diagnostic_reference(id)) == PROCESS_OK);
  check(admitted, "actual APPLICATION admission", id);
  if (!admitted)
    return;
  // Either embedded application first makes a returning syscall: NOP in
  // diagnostic, console WRITE in console. Do not service its original call
  // or resume it after substituting results; only borrow its genuine claim.
  bool resumed = el0_context_resume(diagnostic_reference(id));
  check(resumed, "actual application first trap", id);
  if (!resumed)
    return;
  el0_syscall_request_t call;
  bool claimed = el0_context_syscall_begin(id, &call);
  check(claimed, "claim genuine application request", id);
  if (!claimed)
    return;
  el0_context_info_t info, peer_before, peer_after;
  el0_context_get_info(id, &info);
  check(info.workload == EL0_WORKLOAD_APPLICATION && info.instance &&
      info.state == EL0_CONTEXT_SYSCALL && !info.kernel_failures &&
      call.operation != SYSCALL_EXIT, "live returning APPLICATION claim", id);
  check(!terminal_syscall_authorized(id), "no terminal authority", id);
  el0_context_get_info(peer_id, &peer_before);
  el0_context_get_frame(peer_id, &peer_frame);
  exception_frame_t before, after;
  el0_context_get_frame(id, &before);
  check(user_memory_copy_from(id, model[id], EL0_STACK_VA,
      sizeof(model[id])), "snapshot application stack", id);

  typedef struct {
    uint64_t operation;
    size_t length, capacity, reply_offset;
    int64_t status;
    unsigned int invocations;
  } service_case_t;
  static const service_case_t time_cases[] = {
    {0, 0, 8, 1025, SYSCALL_OK, 1},
    {0, 0, 32, 1025, SYSCALL_OK, 1},
    {0, 1, 8, 1025, SYSCALL_EINVAL, 1},
    {0, 0, 0, 0, SYSCALL_ENOBUFS, 1},
    {0, 0, 7, 1025, SYSCALL_ENOBUFS, 1},
    {UINT64_MAX, 0, 8, 1025, SYSCALL_ENOSYS, 1},
    {1ULL << 32, 0, 8, 1025, SYSCALL_ENOSYS, 1},
    {UINT64_MAX, 1, 0, 0, SYSCALL_ENOSYS, 1},
    {0, 1, 0, 0, SYSCALL_EINVAL, 1},
    {0, 0, 16, 4092, SYSCALL_EFAULT, 0}
  };
  static const service_case_t usb_cases[] = {
    {0, 0, 20, 1025, SYSCALL_OK, 1},
    {0, 0, 32, 1025, SYSCALL_OK, 1},
    {0, 1, 20, 1025, SYSCALL_EINVAL, 1},
    {0, 0, 0, 0, SYSCALL_ENOBUFS, 1},
    {0, 0, 19, 1025, SYSCALL_ENOBUFS, 1},
    {1, 0, 20, 1025, SYSCALL_EACCES, 1},
    {UINT64_MAX, 0, 20, 1025, SYSCALL_ENOSYS, 1},
    {1ULL << 32, 0, 20, 1025, SYSCALL_ENOSYS, 1},
    {1, 1, 0, 0, SYSCALL_EACCES, 1},
    {1, 1, 32, 4076, SYSCALL_EFAULT, 0},
    {(1ULL << 32) | 1, 1, 32, 1025, SYSCALL_ENOSYS, 1},
    {0, 1, 0, 0, SYSCALL_EINVAL, 1},
    {0, 0, 32, 4076, SYSCALL_EFAULT, 0}
  };
  const service_case_t *cases = usb ? usb_cases : time_cases;
  size_t count = usb ? sizeof(usb_cases) / sizeof(usb_cases[0]) :
      sizeof(time_cases) / sizeof(time_cases[0]);
  for (size_t i = 0; i < count; i++) {
    cases_run++;
    memset(model[id] + 1025, 0xa7, 32);
    check(user_memory_copy_to(id, EL0_STACK_VA + 1025, model[id] + 1025,
        32), "seed reply and unused-capacity guards", id);
    uint64_t synthetic[6] = {endpoint, cases[i].operation,
      cases[i].length ? EL0_STACK_VA + 17 : 0, cases[i].length,
      cases[i].capacity ? EL0_STACK_VA + cases[i].reply_offset : 0,
      cases[i].capacity};
    ipc_outcome_t outcome;
    usb_auto_enum_info_t usb_before = {0}, usb_after = {0};
    if (usb)
      check(usb_auto_enum_get_info(&usb_before), "USB snapshot before", id);
    uint64_t first = timer_uptime_us();
    bool transferred = ipc_transfer(id, synthetic, ipc_endpoints,
        ipc_endpoint_count, &outcome);
    uint64_t last = timer_uptime_us();
    check(transferred, "checked synthetic transfer under real claim", id);
    if (!transferred)
      break;
    if (usb) {
      check(usb_auto_enum_get_info(&usb_after), "USB snapshot after", id);
      check(same_usb_status(&usb_before, &usb_after),
          "USB service preserves scheduler status", id);
    }
    size_t reply_length = cases[i].status == SYSCALL_OK ?
        (usb ? 20U : 8U) : 0;
    check(outcome.invariant == IPC_INVARIANT_NONE &&
        outcome.result.status == cases[i].status &&
        outcome.result.length == reply_length &&
        outcome.invocations == cases[i].invocations,
        "service status, length and dispatch count", id);
    check(user_memory_copy_from(id, observed, EL0_STACK_VA,
        sizeof(observed)), "observe service reply", id);
    if (cases[i].status == SYSCALL_OK) {
      if (usb) {
        check_usb_reply(id, &usb_before);
      } else {
        // Independent decoding, not the encoder or public client.
        uint64_t decoded = 0;
        for (unsigned int n = 8; n; n--)
          decoded = decoded * 256U + observed[1025 + n - 1];
        check(decoded - first <= last - first,
            "little-endian uptime within modulo observation interval", id);
      }
      memcpy(model[id] + 1025, observed + 1025, reply_length);
    }
    pages(); // Whole-page guards, unused capacity, errors and peer bytes.
    el0_context_get_info(peer_id, &peer_after);
    check(memcmp(&peer_before, &peer_after, sizeof(peer_before)) == 0,
        "service preserves peer lifecycle", id);
    el0_context_get_frame(peer_id, &after);
    check(memcmp(&peer_frame, &after, sizeof(after)) == 0,
        "service preserves peer frame", id);
    el0_context_get_frame(id, &after);
    check(memcmp(&before, &after, sizeof(after)) == 0,
        "synthetic transfers do not complete genuine call", id);
  }
  check(el0_context_syscall_complete(id, SYSCALL_EINVAL, 0),
      "complete genuine application claim exactly once", id);
  check(!el0_context_syscall_complete(id, SYSCALL_EINVAL, 0),
      "service duplicate completion rejected", id);
  // The substituted result is deliberately not consumed by the application.
  reset();
}

// Borrow only a real returning application syscall. The caller never resumes
// the workload after synthetic transport results have been substituted.
static bool application_claim(unsigned int id) {
  bool resumed = el0_context_resume(diagnostic_reference(id));
  check(resumed, "policy actual application trap", id);
  if (!resumed)
    return false;
  el0_syscall_request_t call;
  bool claimed = el0_context_syscall_begin(id, &call);
  check(claimed && call.operation != SYSCALL_EXIT,
      "policy genuine returning claim", id);
  if (!claimed || call.operation == SYSCALL_EXIT)
    return false;
  bool copied = true;
  for (unsigned int n = 0; n < EL0_CONTEXT_COUNT; n++) {
    if (!el0_context_associated(diagnostic_reference(n))) continue;
    bool snapshot = user_memory_copy_from(n, model[n], EL0_STACK_VA,
        sizeof(model[n]));
    check(snapshot, "application snapshot caller/peer bytes", n);
    copied &= snapshot;
  }
  return copied;
}

static void finish_application_claim(unsigned int id) {
  check(el0_context_syscall_complete(id, SYSCALL_EINVAL, 0),
      "policy complete genuine claim once", id);
  check(!el0_context_syscall_complete(id, SYSCALL_EINVAL, 0),
      "policy duplicate completion rejected", id);
}

static void policy_transfer(unsigned int id, uint64_t operation,
    size_t length, unsigned char value, size_t capacity, bool bad_reply,
    int64_t expected) {
  cases_run++;
  model[id][17] = value;
  model[id][18] = 0xa5;
  memset(model[id] + 1025, 0x6d, 32);
  check(user_memory_copy_to(id, EL0_STACK_VA + 17, model[id] + 17, 2) &&
      user_memory_copy_to(id, EL0_STACK_VA + 1025, model[id] + 1025, 32),
      "policy request and reply guards", id);
  usb_auto_enum_info_t before, after;
  check(usb_auto_enum_get_info(&before), "policy snapshot before", id);
  bool authorized = application_authority_authorized(APPLICATION_GRANT_USB_POLICY,id);
  terminal_info_t terminal_before = terminal_get_info();
  exception_frame_t frame_before, frame_after;
  el0_context_info_t peer_before, peer_after;
  el0_context_get_frame(id, &frame_before);
  el0_context_get_frame((id ? 0U : 1U), &peer_frame);
  el0_context_get_info((id ? 0U : 1U), &peer_before);
  uint64_t args[6] = {IPC_ENDPOINT_USB, operation,
    length ? EL0_STACK_VA + 17 : 0, length,
    capacity ? (bad_reply ? EL0_STACK_TOP - 4 : EL0_STACK_VA + 1025) : 0,
    capacity};
  ipc_outcome_t outcome;
  bool done = ipc_transfer(id, args, ipc_endpoints, ipc_endpoint_count,
      &outcome);
  size_t reply_length = operation == IPC_USB_GET_AUTO_STATUS &&
      expected == SYSCALL_OK ? IPC_USB_AUTO_STATUS_REPLY_SIZE : 0;
  check(done && outcome.invariant == IPC_INVARIANT_NONE &&
      outcome.result.status == expected &&
      outcome.result.length == reply_length &&
      outcome.invocations == (bad_reply ? 0U : 1U),
      "policy transport status, publication and invocation count", id);
  check(usb_auto_enum_get_info(&after), "policy snapshot after", id);
  if (done && outcome.result.status == SYSCALL_OK &&
      operation == IPC_USB_SET_AUTO_ENABLED) {
    policy_exercised = true;
    before.enabled = value != 0;
    if (value)
      before.pending = true; // Enabling requests admission reconsideration.
  }
  check(same_usb_status(&before, &after),
      "policy effects limited to enabled/pending bookkeeping", id);
  check(application_authority_authorized(APPLICATION_GRANT_USB_POLICY,id) == authorized,
      "policy endpoint leaves authority unchanged", id);
  terminal_info_t terminal_after = terminal_get_info();
  check(terminal_before.state == terminal_after.state &&
      terminal_before.context_id == terminal_after.context_id &&
      terminal_before.instance == terminal_after.instance &&
      terminal_before.transitions == terminal_after.transitions,
      "policy endpoint leaves terminal unchanged", id);
  if (reply_length) {
    check(user_memory_copy_from(id, observed, EL0_STACK_VA, sizeof(observed)),
        "policy GET reply observation", id);
    check_usb_reply(id, &before);
    memcpy(model[id] + 1025, observed + 1025, reply_length);
  }
  pages();
  el0_context_get_frame(id, &frame_after);
  check(memcmp(&frame_before, &frame_after, sizeof(frame_before)) == 0,
      "policy transfer retains genuine pending frame", id);
  el0_context_get_frame((id ? 0U : 1U), &frame_after);
  el0_context_get_info((id ? 0U : 1U), &peer_after);
  check(memcmp(&peer_frame, &frame_after, sizeof(peer_frame)) == 0 &&
      memcmp(&peer_before, &peer_after, sizeof(peer_before)) == 0,
      "policy preserves peer frame and lifecycle", id);
}

static void policy_cases(void) {
  case_name = "USB instance authority and SET";
  uint64_t instances[EL0_CONTEXT_COUNT] = {0}, old_instance = 0;
  uint64_t args[6] = {IPC_ENDPOINT_USB, IPC_USB_SET_AUTO_ENABLED,
    EL0_STACK_VA + 17, 1, 0, 0};
  if (!reset())
    return;
  application_authority_step(); // Both slots EMPTY: no unrelated live grant.
  if (!start(0, args, ipc_diag_trap))
    return;
  check(!application_authority_grant(APPLICATION_GRANT_USB_POLICY,diagnostic_reference(0)),
      "deny DIAGNOSTIC grant", 0);
  run("SET denies DIAGNOSTIC", 0, args, SYSCALL_EACCES, 0, 1,
      REAL_TABLE, IPC_INVARIANT_NONE);
  if (!reset())
    return;
  case_name = "USB instance authority and SET";
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    bool admitted = (el0_context_create_fatal_application(id,development_application(),
        diagnostic_created(id)) == PROCESS_OK &&
      el0_context_launch(diagnostic_reference(id)) == PROCESS_OK);
    check(admitted, "policy actual APPLICATION admission", id);
    if (!admitted)
      goto cleanup;
    el0_context_info_t info;
    el0_context_get_info(id, &info);
    instances[id] = info.instance;
  }
  check(!application_authority_grant(APPLICATION_GRANT_USB_POLICY,diagnostic_reference(EL0_CONTEXT_COUNT)),
      "deny invalid grant ID", 0);
  check(application_authority_grant(APPLICATION_GRANT_USB_POLICY,diagnostic_reference(0)),
      "grant READY instance without terminal", 0);
  check(!application_authority_grant(APPLICATION_GRANT_USB_POLICY,diagnostic_reference(0)) &&
      !application_authority_grant(APPLICATION_GRANT_USB_POLICY,diagnostic_reference(1)),
      "cannot replace same or peer live grant", 0);
  application_authority_step(); // READY owner remains live.
  if (!application_claim(1))
    goto cleanup;
  check(!application_authority_authorized(APPLICATION_GRANT_USB_POLICY,1), "peer not authorized", 1);
  policy_transfer(1, 0, 0, 0, 32, false, SYSCALL_OK);
  policy_transfer(1, 1, 1, 1, 0, false, SYSCALL_EACCES);
  policy_transfer(1, 1, 0, 0, 0, false, SYSCALL_EACCES);
  policy_transfer(1, 1, 1, 1, 32, true, SYSCALL_EFAULT);
  finish_application_claim(1);
  if (!application_claim(0))
    goto cleanup;
  check(!terminal_syscall_authorized(0) && application_authority_authorized(APPLICATION_GRANT_USB_POLICY,0),
      "SET authority independent of terminal", 0);
  application_authority_step(); // Claimed service: no reconciliation.
  application_authority_revoke(APPLICATION_GRANT_USB_POLICY,1, instances[0]);
  application_authority_revoke(APPLICATION_GRANT_USB_POLICY,0, instances[1]);
  check(application_authority_authorized(APPLICATION_GRANT_USB_POLICY,0),
      "mismatched revokes have no effect", 0);
  policy_transfer(0, 1, 0, 0, 0, false, SYSCALL_EINVAL);
  policy_transfer(0, 1, 2, 0, 0, false, SYSCALL_EINVAL);
  policy_transfer(0, 1, 1, 2, 0, false, SYSCALL_EINVAL);
  policy_transfer(0, 1, 1, 255, 0, false, SYSCALL_EINVAL);
  policy_transfer(0, UINT64_MAX - 1, 2, 0, 0, false, SYSCALL_ENOSYS);
  policy_transfer(0, UINT64_MAX, 0, 0, 0, false, SYSCALL_ENOSYS);
  policy_transfer(0, 1ULL << 32, 0, 0, 0, false, SYSCALL_ENOSYS);
  policy_transfer(0, 1, 1, 1, 32, true, SYSCALL_EFAULT);
  policy_transfer(0, 1, 1, 0, 0, false, SYSCALL_OK);
  policy_transfer(0, 1, 1, 1, 0, false, SYSCALL_OK);
  policy_transfer(0, 1, 1, 1, 32, false, SYSCALL_OK); // Repeated enable.
  policy_transfer(0, 1, 1, 0, 32, false, SYSCALL_OK);
  application_authority_revoke(APPLICATION_GRANT_USB_POLICY,0, instances[0]);
  check(!application_authority_authorized(APPLICATION_GRANT_USB_POLICY,0), "matching explicit revoke", 0);
  policy_transfer(0, 1, 1, 1, 0, false, SYSCALL_EACCES);
  finish_application_claim(0);
  check(application_authority_grant(APPLICATION_GRANT_USB_POLICY,diagnostic_reference(0)),
      "grant YIELDED after explicit revoke", 0);
  application_authority_step();
  check(!application_authority_grant(APPLICATION_GRANT_USB_POLICY,diagnostic_reference(1)),
      "YIELDED owner survives reconciliation", 1);
  old_instance = instances[0];
  check(diagnostic_retire(0), "reset old owner after releasing claim", 0);
  bool replaced = (el0_context_create_fatal_application(0,development_application(),
      diagnostic_created(0)) == PROCESS_OK &&
      el0_context_launch(diagnostic_reference(0)) == PROCESS_OK);
  check(replaced, "actual replacement admission without reconciliation", 0);
  if (!replaced)
    goto cleanup;
  el0_context_info_t replacement;
  el0_context_get_info(0, &replacement);
  instances[0] = replacement.instance;
  check(instances[0] && instances[0] != old_instance,
      "fresh trusted instance", 0);
  if (!application_claim(0))
    goto cleanup;
  check(!application_authority_authorized(APPLICATION_GRANT_USB_POLICY,0),
      "stale association denied before step", 0);
  policy_transfer(0, 1, 1, 1, 0, false, SYSCALL_EACCES);
  policy_transfer(0, 0, 0, 0, 32, false, SYSCALL_OK);
  finish_application_claim(0);
  application_authority_step();
  check(application_authority_grant(APPLICATION_GRANT_USB_POLICY,diagnostic_reference(0)),
      "fresh grant after stale reconciliation", 0);
  application_authority_revoke(APPLICATION_GRANT_USB_POLICY,0, old_instance);
  check(!application_authority_grant(APPLICATION_GRANT_USB_POLICY,diagnostic_reference(1)),
      "old cleanup cannot revoke fresh grant", 1);
  application_authority_revoke(APPLICATION_GRANT_USB_POLICY,0, instances[0]);
  check(application_authority_grant(APPLICATION_GRANT_USB_POLICY,diagnostic_reference(1)),
      "matching revoke frees sole association", 1);
  application_authority_revoke(APPLICATION_GRANT_USB_POLICY,1, instances[1]);
  check(application_authority_grant(APPLICATION_GRANT_USB_POLICY,diagnostic_reference(0)),
      "no surviving peer test grant", 0);
  uint64_t terminated_instance = instances[0];
  check(el0_context_terminate((process_ref_t){0, terminated_instance}),
      "trusted application termination through lifetime owner", 0);
  el0_context_info_t terminated;
  el0_context_get_info(0, &terminated);
  check(terminated.state == EL0_CONTEXT_EXITED &&
      terminated.lifetime == EL0_INSTANCE_TERMINATED &&
      terminated.termination == EL0_TERMINATION_TRUSTED &&
      terminated.reclamation == INSTANCE_RECLAIM_COMPLETE,
      "termination retains identity with completed resource barrier", 0);
  check(!application_authority_authorized(APPLICATION_GRANT_USB_POLICY,0) &&
      !application_authority_grant(APPLICATION_GRANT_USB_POLICY,diagnostic_reference(0)),
      "termination immediately revokes authority and denies new grants", 0);
  exception_frame_t terminated_frame, retained_frame;
  el0_context_get_frame(0, &terminated_frame);
  check(el0_context_terminate((process_ref_t){0, terminated_instance}),
      "repeated exact-instance termination is safe", 0);
  el0_context_get_frame(0, &retained_frame);
  check(memcmp(&terminated_frame, &retained_frame,
      sizeof(retained_frame)) == 0, "termination retains saved frame", 0);
  check(diagnostic_retire(0) &&
      el0_context_create_fatal_application(0,development_application(),diagnostic_created(0)) == PROCESS_OK &&
      el0_context_launch(diagnostic_reference(0)) == PROCESS_OK,
      "destruction then fresh creation after reclamation",0);
  el0_context_get_info(0, &replacement);
  instances[0] = replacement.instance;
  check(instances[0] > terminated_instance,
      "fresh creation publishes distinct identity", 0);
  if (!application_claim(0))
    goto cleanup;
  check(!application_authority_authorized(APPLICATION_GRANT_USB_POLICY,0),
      "fresh creation does not inherit authority", 0);
  policy_transfer(0, 1, 1, 1, 0, false, SYSCALL_EACCES);
  finish_application_claim(0);
cleanup:
  application_authority_revoke(APPLICATION_GRANT_USB_POLICY,0, old_instance);
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++)
    application_authority_revoke(APPLICATION_GRANT_USB_POLICY,id, instances[id]);
  reset(); // Releases any test-owned claim after a setup failure.
  application_authority_step();
}

static unsigned char memory_reply[IPC_MAX_REPLY];

static void information_transfer(unsigned int id, uint64_t endpoint,
    uint64_t operation,
    const unsigned char *request, size_t length, size_t capacity,
    int64_t expected, size_t reply_length) {
  cases_run++;
  if (length) {
    memcpy(model[id] + 17, request, length);
    check(user_memory_copy_to(id, EL0_STACK_VA + 17, request, length),
        "memory request staging", id);
  }
  memset(model[id] + 1025, 0xa6, sizeof(memory_reply) + 1);
  check(user_memory_copy_to(id, EL0_STACK_VA + 1025, model[id] + 1025,
      sizeof(memory_reply) + 1), "memory reply guards", id);
  uint64_t arguments[6] = {endpoint, operation,
      length ? EL0_STACK_VA + 17 : 0, length,
      capacity ? EL0_STACK_VA + 1025 : 0, capacity};
  ipc_outcome_t outcome;
  bool transferred = ipc_transfer(id, arguments, ipc_endpoints,
      ipc_endpoint_count, &outcome);
  check(transferred && outcome.invariant == IPC_INVARIANT_NONE &&
      outcome.result.status == expected && outcome.result.length == reply_length,
      "memory staged transport status/length", id);
  if (transferred && outcome.result.status == SYSCALL_OK &&
      outcome.result.length <= sizeof(memory_reply)) {
    check(user_memory_copy_from(id, memory_reply, EL0_STACK_VA + 1025,
        outcome.result.length), "read memory wire reply", id);
    memcpy(model[id] + 1025, memory_reply, outcome.result.length);
  }
  pages(); // Full caller/peer backing and trailing guard preservation.
}

static void memory_transfer(unsigned int id, uint64_t operation,
    const unsigned char *request, size_t length, size_t capacity,
    int64_t expected, size_t reply_length) {
  information_transfer(id, IPC_ENDPOINT_MEMORY, operation, request, length,
      capacity, expected, reply_length);
}

static uint64_t memory_u64(const unsigned char *bytes) {
  return usb_wire_u32(bytes) | ((uint64_t)usb_wire_u32(bytes + 4) << 32);
}

static void memory_cases(void) {
  case_name = "memory information and instance authority";
  if (!reset()) return;
  uint64_t diagnostic[6] = {IPC_ENDPOINT_MEMORY, IPC_MEMORY_SUMMARY,
      0, 0, EL0_STACK_VA + 1025, IPC_MEMORY_SUMMARY_SIZE};
  run("memory denies DIAGNOSTIC workload", 0, diagnostic, SYSCALL_EACCES,
      0, 1, REAL_TABLE, IPC_INVARIANT_NONE);
  if (!reset()) return;
  case_name = "memory information and instance authority";
  if (!(el0_context_create_fatal_application(0,development_application(),
      diagnostic_created(0)) == PROCESS_OK &&
      el0_context_launch(diagnostic_reference(0)) == PROCESS_OK) ||
      !(el0_context_create_fatal_application(1,development_application(),
      diagnostic_created(1)) == PROCESS_OK &&
      el0_context_launch(diagnostic_reference(1)) == PROCESS_OK))
    goto cleanup;
  el0_context_info_t owner;
  el0_context_get_info(0, &owner);
  check(application_authority_grant(APPLICATION_GRANT_OBSERVATION,diagnostic_reference(0)),
      "grant memory observation", 0);
  if (!application_claim(0)) goto cleanup;
  memory_transfer(0, IPC_MEMORY_SUMMARY, NULL, 0, sizeof(memory_reply),
      SYSCALL_OK, IPC_MEMORY_SUMMARY_SIZE);
  const startup_observations_t *startup = startup_observations_get();
  page_stats_t before, during, after;
  bool have_pages = page_get_stats(&before);
  check(memory_reply[0] == startup->board_valid &&
      memory_reply[2] == startup->arm_valid &&
      usb_wire_u32(memory_reply + 8) == startup->board_revision &&
      memory_u64(memory_reply + 24) == startup->installed_bytes &&
      memory_u64(memory_reply + 32) == startup->arm_size &&
      memory_u64(memory_reply + 40) == mmu_ram_mapped_bytes() &&
      memory_reply[6] == have_pages &&
      (!have_pages || (memory_u64(memory_reply + 56) == before.total_pages &&
       memory_u64(memory_reply + 64) == before.reserved_pages &&
       memory_u64(memory_reply + 72) == before.allocated_pages &&
       memory_u64(memory_reply + 80) == before.free_pages)),
      "summary matches startup/MMU/allocator owners", 0);
  memory_transfer(0, IPC_MEMORY_STARTUP_ADDRESS, NULL, 0, 16, SYSCALL_OK, 16);
  check(memory_reply[0] == startup->arm_valid &&
      memory_u64(memory_reply + 8) == startup->arm_base,
      "authorized startup base", 0);
  const fdt_memory_map_t *fdt = memory_information_fdt();
  const physmem_map_t *physical = physmem_get_map();
  for (uint64_t op = IPC_MEMORY_FDT_BANK;
       op <= IPC_MEMORY_PHYSICAL_RESERVATION; op++) {
    bool firmware = op <= IPC_MEMORY_FDT_RESERVATION;
    bool bank = op == IPC_MEMORY_FDT_BANK || op == IPC_MEMORY_PHYSICAL_BANK;
    bool valid = firmware ? fdt != NULL : physical != NULL;
    unsigned int count = !valid ? 0 : firmware ?
        (bank ? fdt->bank_count : fdt->reservation_count) :
        (bank ? physical->bank_count : physical->reservation_count);
    for (unsigned int i = 0; i <= count; i++) {
      unsigned char index[8] = {0};
      index[0] = i; // All authoritative static capacities are below 256.
      memory_transfer(0, op, index, 8, 32, SYSCALL_OK, 32);
      check(usb_wire_u32(memory_reply) == (!valid ? IPC_MEMORY_RECORD_UNAVAILABLE :
          i == count ? IPC_MEMORY_RECORD_END : IPC_MEMORY_RECORD_PRESENT) &&
          usb_wire_u32(memory_reply + 4) == i && !usb_wire_u32(memory_reply + 12),
          "inventory presence/end and canonical reserved fields", 0);
      if (!valid || i == count) continue;
      uint64_t base = firmware ? (bank ? fdt->banks[i].address :
          fdt->reservations[i].range.address) : (bank ? physical->banks[i].address :
          physical->reservations[i].address);
      uint64_t size = firmware ? (bank ? fdt->banks[i].size :
          fdt->reservations[i].range.size) : (bank ? physical->banks[i].size :
          physical->reservations[i].size);
      check(memory_u64(memory_reply + 16) == base &&
          memory_u64(memory_reply + 24) == size,
          "inventory preserves source addresses/extents", 0);
      uint32_t kind = IPC_MEMORY_KIND_BANK;
      if (!bank && firmware)
        kind = fdt->reservations[i].kind == FDT_RESERVE_HEADER ?
            IPC_MEMORY_KIND_FDT_HEADER : IPC_MEMORY_KIND_FDT_NODE;
      if (!bank && !firmware) {
        switch (physical->reservations[i].kind) {
          case PHYSMEM_RESERVED_FDT_HEADER: kind = IPC_MEMORY_KIND_FDT_HEADER; break;
          case PHYSMEM_RESERVED_FDT_NODE: kind = IPC_MEMORY_KIND_FDT_NODE; break;
          case PHYSMEM_RESERVED_KERNEL: kind = IPC_MEMORY_KIND_KERNEL; break;
          case PHYSMEM_RESERVED_FDT_ORIGINAL: kind = IPC_MEMORY_KIND_ORIGINAL_FDT; break;
          case PHYSMEM_RESERVED_LOW_PAGE: kind = IPC_MEMORY_KIND_LOW_PAGE; break;
        }
      }
      check(usb_wire_u32(memory_reply + 8) == kind,
          "reservation provenance has explicit stable wire meaning", 0);
    }
  }
  paddr_t allocated;
  if (have_pages && page_alloc(&allocated)) {
    page_get_stats(&during);
    memory_transfer(0, IPC_MEMORY_SUMMARY, NULL, 0, sizeof(memory_reply),
        SYSCALL_OK, IPC_MEMORY_SUMMARY_SIZE);
    check(during.allocated_pages == before.allocated_pages + 1 &&
        memory_u64(memory_reply + 72) == during.allocated_pages &&
        memory_u64(memory_reply + 80) == during.free_pages,
        "live summary reflects controlled allocator change outside handler", 0);
    check(page_free(allocated) && page_get_stats(&after) &&
        !memcmp(&before, &after, sizeof(before)), "allocator fixture restored", 0);
  }
  unsigned char malformed[8] = {0,0,0,0,1,0,0,0};
  memory_transfer(0, IPC_MEMORY_FDT_BANK, malformed, 8, 32, SYSCALL_EINVAL, 0);
  memory_transfer(0, IPC_MEMORY_FDT_BANK, malformed, 7, 32, SYSCALL_EINVAL, 0);
  memory_transfer(0, IPC_MEMORY_SUMMARY, malformed, 1, 136, SYSCALL_EINVAL, 0);
  memory_transfer(0, IPC_MEMORY_SUMMARY, NULL, 0, 135, SYSCALL_ENOBUFS, 0);
  memory_transfer(0, 1ULL << 32, NULL, 0, 136, SYSCALL_ENOSYS, 0);
  finish_application_claim(0);
  if (!application_claim(1)) goto cleanup;
  memory_transfer(1, IPC_MEMORY_SUMMARY, NULL, 0, 136, SYSCALL_OK, 136);
  for (uint64_t op = 1; op <= 5; op++)
    memory_transfer(1, op, NULL, 0, 0, SYSCALL_EACCES, 0);
  finish_application_claim(1);
  check(!application_authority_grant(APPLICATION_GRANT_OBSERVATION,diagnostic_reference(1)),
      "peer cannot replace live grant", 1);
  check(el0_context_terminate((process_ref_t){0, owner.instance}) &&
      !application_authority_grant(APPLICATION_GRANT_OBSERVATION,diagnostic_reference(0)),
          "terminated instance denied", 0);
  check(diagnostic_retire(0) && (el0_context_create_fatal_application(0,development_application(),
      diagnostic_created(0)) == PROCESS_OK &&
      el0_context_launch(diagnostic_reference(0)) == PROCESS_OK), "fresh memory observer admission", 0);
  if (!application_claim(0)) goto cleanup;
  memory_transfer(0, IPC_MEMORY_STARTUP_ADDRESS, NULL, 0, 16, SYSCALL_EACCES, 0);
  finish_application_claim(0);
cleanup:
  reset(); // Only test-owned contexts; lifecycle revokes their grants.
}

static void system_cases(void) {
  case_name = "system observations and independent controls";
  if (!reset()) return;
  uint64_t diagnostic[6] = {IPC_ENDPOINT_SYSTEM, IPC_SYSTEM_CACHE,
    0, 0, EL0_STACK_VA + 1025, IPC_SYSTEM_CACHE_SIZE};
  run("system denies DIAGNOSTIC workload", 0, diagnostic, SYSCALL_EACCES,
      0, 1, REAL_TABLE, IPC_INVARIANT_NONE);
  case_name = "system observations and independent controls";
  if (!reset() || !(el0_context_create_fatal_application(0,development_application(),
      diagnostic_created(0)) == PROCESS_OK &&
      el0_context_launch(diagnostic_reference(0)) == PROCESS_OK) ||
      !(el0_context_create_fatal_application(1,development_application(),
          diagnostic_created(1)) == PROCESS_OK &&
      el0_context_launch(diagnostic_reference(1)) == PROCESS_OK)) goto cleanup;
  if (!application_claim(0)) goto cleanup;
  information_transfer(0, 6, IPC_SYSTEM_CACHE, NULL, 0, 256,
      SYSCALL_OK, IPC_SYSTEM_CACHE_SIZE);
  cache_info_t cache = {0};
  bool valid = cache_get_info(&cache);
  check(memory_u64(memory_reply) == (valid ? 0U : 1U) &&
      (!valid || (memory_u64(memory_reply + 8) == cache.data_line_size &&
       memory_u64(memory_reply + 16) == cache.instruction_line_size)),
      "system cache matches authoritative geometry", 0);
  information_transfer(0, 6, IPC_SYSTEM_FDT_INFO, NULL, 0, 256,
      SYSCALL_OK, IPC_SYSTEM_FDT_INFO_SIZE);
  const fdt_info_t *fdt = system_information_fdt();
  check(memory_u64(memory_reply) == (fdt ? 0U : 1U) &&
      (!fdt || memory_u64(memory_reply + 8) == fdt->total_size),
      "system cached FDT metadata matches source", 0);
  for (unsigned int op = IPC_SYSTEM_IRQ_REQUEST; op <= IPC_SYSTEM_IRQ_REQUEST_STATUS; op++)
    information_transfer(0, 6, op, NULL, 0, 0, SYSCALL_EACCES, 0);
  information_transfer(0, 6, IPC_SYSTEM_CACHE_REGISTERS, NULL, 0, 256,
      SYSCALL_EACCES, 0);
  information_transfer(0, 6, IPC_SYSTEM_AUDIT_CONTROL, NULL, 0, 0,
      SYSCALL_EACCES, 0);
  finish_application_claim(0);
  if (!reset() || !(el0_context_create_fatal_application(0,development_application(),
      diagnostic_created(0)) == PROCESS_OK &&
      el0_context_launch(diagnostic_reference(0)) == PROCESS_OK) ||
      !(el0_context_create_fatal_application(1,development_application(),
          diagnostic_created(1)) == PROCESS_OK &&
      el0_context_launch(diagnostic_reference(1)) == PROCESS_OK)) goto cleanup;
  el0_context_info_t owner, peer;
  el0_context_get_info(0, &owner); el0_context_get_info(1, &peer);
  check(application_authority_grant(APPLICATION_GRANT_OBSERVATION,diagnostic_reference(0)) &&
      system_irq_authority_grant(diagnostic_reference(0)) &&
          system_audit_authority_grant(diagnostic_reference(0)),
      "explicit independent system grants", 0);
  if (!application_claim(0)) goto cleanup;
  information_transfer(0, 6, IPC_SYSTEM_CACHE_REGISTERS, NULL, 0, 256,
      SYSCALL_OK, IPC_SYSTEM_CACHE_REGISTERS_SIZE);
  check(memory_u64(memory_reply + 8) == cache.ctr_el0,
      "authorized raw CTR source", 0);
  unsigned char request[16] = {1};
  for (unsigned int i = 0; i < 8; i++) request[8+i] = peer.instance >> (8U*i);
  information_transfer(0, 6, IPC_SYSTEM_PROCESS, request, 16, 256,
      SYSCALL_OK, IPC_SYSTEM_PROCESS_SIZE);
  check(!memory_u64(memory_reply) && memory_u64(memory_reply + 8) == 1 &&
      memory_u64(memory_reply + 16) == peer.instance,
      "peer observation retains trusted instance identity", 0);
  uint64_t stale = peer.instance == UINT64_MAX ? peer.instance - 1 : peer.instance + 1;
  for (unsigned int i = 0; i < 8; i++) request[8+i] = stale >> (8U*i);
  information_transfer(0, 6, IPC_SYSTEM_PROCESS_MAPPING, request, 16, 256,
      SYSCALL_OK, IPC_SYSTEM_PROCESS_MAPPING_SIZE);
  check(memory_u64(memory_reply) == IPC_SYSTEM_STALE,
      "stale context detail observation is explicit", 0);
  memset(request, 0, sizeof(request)); request[0] = 1;
  information_transfer(0, 6, IPC_SYSTEM_IRQ_REQUEST, request, 8,
      IPC_SYSTEM_IRQ_REQUEST_SIZE - 1, SYSCALL_ENOBUFS, 0);
  information_transfer(0, 6, IPC_SYSTEM_AUDIT_CONTROL, request, 8,
      IPC_SYSTEM_AUDIT_CONTROL_SIZE - 1, SYSCALL_ENOBUFS, 0);
  information_transfer(0, 6, (1ULL << 32) | IPC_SYSTEM_IRQ_REQUEST,
      request, 8, 256, SYSCALL_ENOSYS, 0);
  request[4] = 1;
  information_transfer(0, 6, IPC_SYSTEM_AUDIT_CONTROL, request, 8, 256,
      SYSCALL_EINVAL, 0);
  request[4] = 0;
  information_transfer(0, 6, IPC_SYSTEM_IRQ_REQUEST, request, 8, 256,
      SYSCALL_OK, IPC_SYSTEM_IRQ_REQUEST_SIZE);
  check(memory_u64(memory_reply + 8) == IPC_SYSTEM_CONTROL_PENDING,
      "IRQ request acceptance differs from arming", 0);
  system_control_step();
  check(system_irq_request_status(0).outcome == IPC_SYSTEM_CONTROL_PENDING,
      "IRQ request cannot execute during owned claim", 0);
  finish_application_claim(0);
  // The claim/copy helpers inspect both live contexts. Complete the peer's
  // denial checks before terminating context 0; a terminated APP
  // must remain inaccessible to controlled copies.
  if (!application_claim(1)) goto cleanup;
  information_transfer(1, 6, IPC_SYSTEM_IRQ_REQUEST_STATUS, NULL, 0, 256,
      SYSCALL_EACCES, 0);
  information_transfer(1, 6, IPC_SYSTEM_CACHE_REGISTERS, NULL, 0, 256,
      SYSCALL_EACCES, 0);
  finish_application_claim(1);
  check(system_irq_request_status(0).outcome == IPC_SYSTEM_CONTROL_PENDING,
      "IRQ request remains pending before foreground control step", 0);
  check(el0_context_terminate((process_ref_t){0, owner.instance}),
      "terminate pending IRQ requester", 0);
  check(!user_memory_copy_from(0, memory_reply, EL0_STACK_VA, 1),
      "terminated requester backing remains inaccessible", 0);
  system_control_step();
  check(system_irq_request_status(0).outcome == IPC_SYSTEM_CONTROL_CANCELED,
      "pending IRQ request canceled after authority revocation", 0);
cleanup:
  reset();
  system_control_step();
}

static void usb_midi_observation_cases(void) {
  case_name = "USB/MIDI observations";
  if (!reset() || !(el0_context_create_fatal_application(0,development_application(),
      diagnostic_created(0)) == PROCESS_OK &&
      el0_context_launch(diagnostic_reference(0)) == PROCESS_OK) ||
      !(el0_context_create_fatal_application(1,development_application(),
          diagnostic_created(1)) == PROCESS_OK &&
      el0_context_launch(diagnostic_reference(1)) == PROCESS_OK)) goto cleanup;
  if (!application_claim(0)) goto cleanup;
  information_transfer(0, 4, IPC_USB_RESOURCES, NULL, 0, 256,
      SYSCALL_OK, IPC_USB_RESOURCES_SIZE);
  xhci_resource_info_t resources = {0};
  bool valid = xhci_resource_get_info(&resources);
  check(memory_u64(memory_reply) == (valid ? OBS_PRESENT : OBS_UNAVAILABLE) &&
      (!valid || memory_u64(memory_reply + 8) == resources.downstream_capacity),
      "USB capacity matches authoritative source", 0);
  information_transfer(0, 7, IPC_MIDI_OUTPUT_LOSSES, NULL, 0, 256,
      SYSCALL_EACCES, 0);
  information_transfer(0, 4, (1ULL << 32) | IPC_USB_RESOURCES, NULL, 0, 256,
      SYSCALL_ENOSYS, 0);
  finish_application_claim(0);
  // Synthetic results are not valid application continuations. The console
  // exits after the substituted startup error; obtain a fresh instance for
  // the granted phase rather than resuming that altered application.
  if (!reset() || !(el0_context_create_fatal_application(0,development_application(),
      diagnostic_created(0)) == PROCESS_OK &&
      el0_context_launch(diagnostic_reference(0)) == PROCESS_OK) ||
      !(el0_context_create_fatal_application(1,development_application(),
          diagnostic_created(1)) == PROCESS_OK &&
      el0_context_launch(diagnostic_reference(1)) == PROCESS_OK)) goto cleanup;
  check(application_authority_grant(APPLICATION_GRANT_OBSERVATION,diagnostic_reference(0)),
      "grant USB/MIDI observer", 0);
  if (!application_claim(0)) goto cleanup;
  information_transfer(0, 7, IPC_MIDI_OUTPUT_LOSSES, NULL, 0, 256,
      SYSCALL_OK, IPC_MIDI_OUTPUT_LOSSES_SIZE);
  midi_output_loss_info_t losses = {0};
  valid = midi_output_loss_get_info(&losses);
  check(memory_u64(memory_reply) == (valid ? OBS_PRESENT : OBS_UNAVAILABLE) &&
      (!valid || (memory_u64(memory_reply + 8) == losses.not_submitted &&
       memory_u64(memory_reply + 16) == losses.submitted_unconfirmed)),
      "boot losses preserve submitted/unsubmitted distinction", 0);
  uint64_t begin = timer_now_us();
  ipc_result_t measured = ipc_usb_observation(0, IPC_USB_RESOURCES, NULL, 0,
      memory_reply, sizeof(memory_reply));
  uint64_t usb_us = timer_now_us() - begin;
  begin = timer_now_us();
  ipc_result_t midi = ipc_midi_observation(0, IPC_MIDI_OUTPUT_LOSSES, NULL, 0,
      memory_reply, sizeof(memory_reply));
  uint64_t midi_us = timer_now_us() - begin;
  check(measured.status == SYSCALL_OK && midi.status == SYSCALL_OK,
      "timed handlers succeed under APPLICATION claim", 0);
  finish_application_claim(0);
  if (!application_claim(1)) goto cleanup;
  information_transfer(1, 7, IPC_MIDI_OUTPUT_LOSSES, NULL, 0, 256,
      SYSCALL_EACCES, 0);
  finish_application_claim(1);
  console_printf("Observation handlers: USB resources %llu us, MIDI losses "
      "%llu us (single samples; excludes UART/EL0 formatting).\n",
      (unsigned long long)usb_us, (unsigned long long)midi_us);
cleanup:
  reset();
}

void development_ipc(void) {
  const mmu_address_space_t *kernel = mmu_kernel_address_space();
  if (!el0_diag_idle_ready()) {
    console_puts("IPC test refused: require idle kernel mappings.\n");
    return;
  }
  if (!el0_diag_contexts_empty()) {
    console_puts("IPC test refused: all process slots must be EMPTY; "
        "reset workloads explicitly.\n");
    return;
  }
  checks = failures = cases_run = 0;
  policy_exercised = false;
  usb_auto_enum_info_t initial_policy;
  if (!usb_auto_enum_get_info(&initial_policy)) {
    console_puts("IPC test refused: USB policy observation unavailable.\n");
    return;
  }
  mmu_get_info(&kernel_mmu);
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    echo_cases(id);
    arguments(id);
    invalid_memory(id);
    confidentiality(id);
    service_cases(id, IPC_ENDPOINT_TIME);
    service_cases(id, IPC_ENDPOINT_USB);
  }
  policy_cases();
  memory_cases();
  system_cases();
  usb_midi_observation_cases();
  ownership();
  case_name = "cleanup";
  if (policy_exercised) {
    usb_auto_enum_set_enabled(initial_policy.enabled);
    usb_auto_enum_info_t restored;
    bool restored_ok = usb_auto_enum_get_info(&restored) &&
        restored.enabled == initial_policy.enabled;
    check(restored_ok, "restore USB enabled policy", 0);
    console_printf("USB policy restoration: %s (requested %s). Enabling "
        "requests "
        "reconsideration; pending/deadlines are not restored.\n",
        restored_ok ? "OK" : "FAILED", initial_policy.enabled ? "ON" : "OFF");
  }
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
      "Time/USB/memory/system cases use synthetic arguments under genuine APPLICATION "
      "claims; interactive commands check application-originated IPC.\n"
      "RUNNING/active transitions and post-validation copy failures: "
      "source-inspected only.\n");
  console_printf("IPC transport "
      "test: %s (%u cases, %u checks, %u failures)\n",
      failures ? "FAIL" : "PASS", cases_run, checks, failures);
}
