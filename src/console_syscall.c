#include "console.h"
#include "console_args.h"
#include "console_commands.h"
#include "el0_context_diag.h"
#include "el0_test.h"
#include "string.h"
#include "syscall.h"
#include "syscall_abi.h"
#include "syscall_diag.h"
#include "user_memory.h"

extern const char syscall_diag_program[], syscall_diag_resume[];
extern const char syscall_diag_exit_resume[];
extern const char syscall_diag_bad_svc[], syscall_diag_bad_svc_resume[];
extern const char syscall_diag_bad_yield[], syscall_diag_bad_yield_resume[];
extern const char syscall_diag_bad_exit[], syscall_diag_bad_exit_resume[];
extern const char syscall_diag_bad_fault[];

_Static_assert(sizeof(el0_syscall_request_t) == SYSCALL_DIAG_ROW_BYTES,
    "diagnostic request row");
_Static_assert(SYSCALL_DIAG_TABLE + SYSCALL_DIAG_CALLS *
    SYSCALL_DIAG_ROW_BYTES <= SYSCALL_DIAG_STACK_BYTES,
    "diagnostic stack table");

// Test oracles only. No production request/register state is duplicated.
static el0_syscall_request_t rows[SYSCALL_DIAG_CALLS];
static exception_frame_t previous[EL0_CONTEXT_COUNT];
static unsigned char peer_bytes[4096];
static mmu_info_t kernel_mmu;
static unsigned int checks, failures, call_number;
static const char *phase;

static void check(bool ok, const char *what, unsigned int id) {
  checks++;
  if (!ok) {
    failures++;
    console_printf("syscall FAIL: %s, context %u, call %u, %s\n",
        phase, id, call_number, what);
  }
}

static void idle(void) {
  mmu_info_t now;
  mmu_get_info(&now);
  check(mmu_kernel_valid() && now.ttbr0 == kernel_mmu.ttbr0 &&
      now.ttbr1 == kernel_mmu.ttbr1 && now.sctlr == kernel_mmu.sctlr &&
      now.tcr == kernel_mmu.tcr && now.mair == kernel_mmu.mair,
      "idle TTBR0 and pinned kernel environment", 0);
}

static uint64_t pattern(unsigned int id, unsigned int reg) {
  return 0x1234abcd56780000ULL + ((uint64_t)id << 32) + reg;
}

static el0_syscall_request_t test_case(unsigned int id, unsigned int n,
    int64_t *status, uint64_t *result) {
  el0_syscall_request_t call = {0};
  *status = SYSCALL_OK;
  *result = 0;
  if (n == 1 || n == 18 || n == 20) {
    call.operation = SYSCALL_GET_CONTEXT_ID;
    *result = id;
    if (n == 18) {
      call.arguments[0] = 1U - id; // An attempted peer identity is just data.
      if (id == 0) {
        *status = SYSCALL_EINVAL;
        *result = 0;
      }
    }
  } else if (n >= 2 && n <= 5) {
    const uint64_t unknown[] = {2, UINT64_MAX, 1ULL << 32,
      (1ULL << 32) | SYSCALL_GET_CONTEXT_ID};
    call.operation = unknown[n - 2];
    *status = SYSCALL_ENOSYS;
  } else if (n >= 6 && n <= 17) {
    call.operation = n < 12 ? SYSCALL_NOP : SYSCALL_GET_CONTEXT_ID;
    call.arguments[(n - 6) % 6] = 0x100U + n;
    *status = SYSCALL_EINVAL;
  }
  return call;
}

static bool start(unsigned int id, const char *program) {
  exception_frame_t initial = {.elr = (uintptr_t)program,
    .sp = EL0_STACK_TOP, .sp_el0 = EL0_STACK_TOP, .spsr = 0xa0000000ULL};
  for (unsigned int reg = 2; reg < 31; reg++)
    initial.x[reg] = pattern(id, reg);
  bool ok = el0_context_start(id, &initial);
  check(ok, "start test-owned context", id);
  if (!ok || program != syscall_diag_program)
    return ok;
  for (unsigned int n = 0; n < SYSCALL_DIAG_CALLS; n++) {
    int64_t status;
    uint64_t result;
    rows[n] = test_case(id, n, &status, &result);
  }
  ok = user_memory_copy_to(id, EL0_STACK_TOP - SYSCALL_DIAG_STACK_BYTES +
      SYSCALL_DIAG_TABLE, rows, sizeof(rows));
  check(ok, "seed private fixed request table", id);
  return ok;
}

static bool reset(void) {
  bool ok = true;
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    bool done = el0_context_diag_reset(id);
    check(done, "reset test-owned slot", id);
    ok &= done;
  }
  return ok;
}

static void snapshot_check(unsigned int id, bool exited) {
  uint64_t snapshot[33];
  vaddr_t base = EL0_STACK_TOP - SYSCALL_DIAG_STACK_BYTES;
  if (exited) {
    // Only the fixed test's verified exit site reaches this oracle.
    memcpy(snapshot, (const unsigned char *)el0_stack_backing(id) +
        (base - EL0_STACK_VA), sizeof(snapshot));
  } else {
    bool ok = user_memory_copy_from(id, snapshot, base, sizeof(snapshot));
    check(ok, "read resumed register snapshot", id);
    if (!ok)
      return;
  }
  check(memcmp(snapshot, previous[id].x, sizeof(previous[id].x)) == 0,
      "all resumed x0-x30 captured before scratch use", id);
  check(snapshot[31] == (previous[id].spsr & 0xf0000000ULL) &&
      snapshot[32] == previous[id].sp_el0, "resumed NZCV/SP_EL0", id);
}

static bool same_peer(const el0_context_info_t *a,
    const el0_context_info_t *b) {
  return a->state == b->state && a->resumptions == b->resumptions &&
      a->yields == b->yields && a->result == b->result &&
      a->kernel_failures == b->kernel_failures &&
      a->expected_daif == b->expected_daif &&
      a->virtual_stack == b->virtual_stack &&
      a->physical_stack == b->physical_stack &&
      a->address_space_root == b->address_space_root &&
      a->entered_root == b->entered_root &&
      a->trapped_root == b->trapped_root &&
      a->restored_root == b->restored_root &&
      a->address_space_ok == b->address_space_ok &&
      a->stack_mapping.read_physical == b->stack_mapping.read_physical &&
      a->stack_mapping.write_physical == b->stack_mapping.write_physical &&
      a->stack_mapping.valid == b->stack_mapping.valid &&
      a->stack_mapping.checked == b->stack_mapping.checked;
}

// Test peer state around every successful/error call and owned fault.
static bool enter(unsigned int id, bool service) {
  unsigned int peer = 1U - id;
  el0_context_info_t before, after;
  exception_frame_t old_frame, new_frame;
  el0_context_get_info(peer, &before);
  bool old_valid = el0_context_get_frame(peer, &old_frame);
  memcpy(peer_bytes, el0_stack_backing(peer), sizeof(peer_bytes));
  bool ok = service ? syscall_resume(id) : el0_context_resume(id);
  el0_context_get_info(peer, &after);
  bool new_valid = el0_context_get_frame(peer, &new_frame);
  check(same_peer(&before, &after) && old_valid == new_valid &&
      memcmp(&old_frame, &new_frame, sizeof(old_frame)) == 0 &&
      memcmp(peer_bytes, el0_stack_backing(peer), sizeof(peer_bytes)) == 0,
      "peer lifecycle/frame/backing unchanged", id);
  check(ok, "bounded entry and foreground service", id);
  idle();
  return ok;
}

static bool step(unsigned int id, unsigned int n) {
  call_number = n;
  if (!enter(id, true))
    return false;
  el0_context_info_t info;
  exception_frame_t frame;
  el0_context_get_info(id, &info);
  el0_context_get_frame(id, &frame);
  bool ok = info.state == EL0_CONTEXT_YIELDED && info.yields == 0 &&
      info.result == 0 && info.resumptions == n + 1U &&
      !info.kernel_failures && info.address_space_ok &&
      info.stack_mapping.valid;
  check(ok, "serviced call, no diagnostic yield/result mutation", id);
  if (!ok)
    return false;
  if (n)
    snapshot_check(id, false);
  int64_t status;
  uint64_t result;
  el0_syscall_request_t call = test_case(id, n, &status, &result);
  check(frame.x[0] == (uint64_t)status && frame.x[1] == result,
      "operation status/result and trusted caller identity", id);
  for (unsigned int reg = 2; reg < 31; reg++) {
    uint64_t value = reg < 6 ? call.arguments[reg] :
        reg == 8 ? call.operation : pattern(id, reg);
    bool preserved = frame.x[reg] == value;
    check(preserved, "preserved non-result register", id);
    if (!preserved)
      console_printf("  Register x%u\n", reg);
  }
  ok = frame.elr == (uintptr_t)syscall_diag_resume &&
      frame.sp == EL0_STACK_TOP - SYSCALL_DIAG_STACK_BYTES &&
      frame.sp_el0 == frame.sp &&
      frame.spsr == (0xa0000000ULL | info.expected_daif);
  check(ok, "following instruction, SP and full saved PSTATE", id);
  previous[id] = frame;
  return ok;
}

static bool finish(unsigned int id) {
  call_number = SYSCALL_DIAG_CALLS;
  if (!enter(id, true))
    return false;
  el0_context_info_t info;
  exception_frame_t frame;
  el0_context_get_info(id, &info);
  el0_context_get_frame(id, &frame);
  bool ok = info.state == EL0_CONTEXT_EXITED && info.result == 42 &&
      info.yields == 0 && info.resumptions == SYSCALL_DIAG_CALLS + 1 &&
      !info.kernel_failures && info.address_space_ok &&
      frame.elr == (uintptr_t)syscall_diag_exit_resume;
  check(ok, "finite exit at narrowly admitted diagnostic site", id);
  if (ok)
    snapshot_check(id, true);
  return ok;
}

static bool workloads(bool interleaved) {
  if (interleaved) {
    if (!start(0, syscall_diag_program) || !start(1, syscall_diag_program))
      return false;
    for (unsigned int n = 0; n < SYSCALL_DIAG_CALLS; n++) {
      if (!step(0, n) || !step(1, n))
        return false;
    }
    return finish(0) && finish(1);
  }
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    if (!start(id, syscall_diag_program))
      return false;
    for (unsigned int n = 0; n < SYSCALL_DIAG_CALLS; n++) {
      if (!step(id, n))
        return false;
    }
    if (!finish(id) || !reset())
      return false;
  }
  return true;
}

static void no_request(unsigned int id) {
  el0_context_info_t before, after;
  exception_frame_t old_frame, new_frame;
  el0_context_get_info(id, &before);
  el0_context_get_frame(id, &old_frame);
  el0_syscall_request_t call;
  check(!el0_context_syscall_begin(id, &call), "no request to claim", id);
  check(!el0_context_syscall_complete(id, SYSCALL_OK, 99),
      "no request to complete", id);
  check(!syscall_service(id), "no request to service", id);
  el0_context_get_info(id, &after);
  el0_context_get_frame(id, &new_frame);
  check(same_peer(&before, &after) &&
      memcmp(&old_frame, &new_frame, sizeof(old_frame)) == 0,
      "rejected request operations preserve lifecycle/frame", id);
  idle();
}

static bool lifecycle(void) {
  no_request(0);
  no_request(1);
  no_request(EL0_CONTEXT_COUNT);
  no_request(UINT32_MAX);
  check(!el0_context_resume(EL0_CONTEXT_COUNT) &&
      !syscall_resume(UINT32_MAX), "invalid resume identities", 0);
  if (!start(0, syscall_diag_program) || !start(1, syscall_diag_program) ||
      !enter(0, false) || !enter(1, false))
    return false;
  exception_frame_t before[2], after;
  el0_context_info_t info;
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    el0_context_get_info(id, &info);
    check(info.state == EL0_CONTEXT_SYSCALL && info.yields == 0 &&
        info.result == 0 && el0_context_owns_stack(id),
        "pending request owns backing without cooperative yield", id);
    check(!el0_context_resume(id), "cannot resume incomplete call", id);
    check(!syscall_resume(id), "foreground wrapper cannot bypass pending",
        id);
    check(!el0_context_syscall_complete(id, SYSCALL_OK, 99),
        "unclaimed completion rejected", id);
    check(user_memory_validate(id, EL0_STACK_VA + 3, 13, USER_MEMORY_READ)
        && user_memory_validate(id, EL0_STACK_VA + 3, 13,
            USER_MEMORY_WRITE), "pending caller user-memory admission", id);
    el0_context_get_frame(id, &before[id]);
  }
  el0_syscall_request_t call;
  check(!el0_context_syscall_begin(0, NULL), "NULL request output", 0);
  bool claimed = el0_context_syscall_begin(0, &call);
  check(claimed, "claim captured caller 0 request", 0);
  if (!claimed)
    return false;
  check(call.operation == before[0].x[8] &&
      memcmp(call.arguments, before[0].x, sizeof(call.arguments)) == 0,
      "capture operation/arguments from persistent frame", 0);
  check(el0_context_syscall_owned(0) && !el0_context_syscall_owned(1),
      "single foreground service owner", 0);
  check(!el0_context_syscall_begin(1, &call) &&
      !el0_context_syscall_begin(0, &call), "no nested service claim", 0);
  check(!el0_context_syscall_complete(1, SYSCALL_OK, 99),
      "wrong completion while peer also pending", 1);
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    check(!el0_context_reset(id) && !el0_context_resume(id),
        "no reset/resume while service claim owned", id);
    check(user_memory_validate(id, EL0_STACK_VA, 1, USER_MEMORY_READ),
        "claimed dispatch retains foreground copy environment", id);
    el0_context_get_frame(id, &after);
    check(memcmp(&before[id], &after, sizeof(after)) == 0,
        "rejected lifecycle operations preserve frame", id);
  }
  check(el0_context_syscall_complete(0, SYSCALL_EINVAL, UINT64_MAX),
      "controlled completion normalises failure result", 0);
  before[0].x[0] = (uint64_t)(int64_t)SYSCALL_EINVAL;
  before[0].x[1] = 0;
  el0_context_get_frame(0, &after);
  check(memcmp(&before[0], &after, sizeof(after)) == 0,
      "completion changes only x0/x1", 0);
  check(!el0_context_syscall_complete(0, SYSCALL_OK, 1),
      "duplicate completion rejected", 0);
  check(syscall_service(1), "peer request remains independently serviceable",
      1);
  el0_context_get_frame(1, &after);
  check(memcmp(&before[1], &after, sizeof(after)) == 0,
      "NOP completion preserves all non-result frame fields", 1);
  if (!reset() || !start(0, syscall_diag_program) || !enter(0, false))
    return false;
  check(el0_context_reset(0), "reset unclaimed pending request", 0);
  no_request(0);
  if (!start(0, syscall_diag_program))
    return false;
  no_request(0); // READY does not revive the previous request.
  return step(0, 0);
}

static bool faults(void) {
  const struct {
    const char *program;
    const char *pc;
    uint64_t syndrome;
  } cases[] = {
    {syscall_diag_bad_svc, syscall_diag_bad_svc_resume, 0x56000042},
    {syscall_diag_bad_yield, syscall_diag_bad_yield_resume, 0x56000040},
    {syscall_diag_bad_exit, syscall_diag_bad_exit_resume, 0x56000041},
    {syscall_diag_bad_fault, syscall_diag_bad_fault, 0xf2000000}
  };
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    for (unsigned int n = 0; n < sizeof(cases) / sizeof(cases[0]); n++) {
      call_number = n;
      if (!reset() || !start(1U - id, syscall_diag_program) ||
          !start(id, cases[n].program) || !enter(id, true))
        return false;
      el0_context_info_t info;
      el0_context_fault_t fault;
      el0_context_get_info(id, &info);
      check(info.state == EL0_CONTEXT_FAULTED && info.yields == 0 &&
          !info.kernel_failures && info.address_space_ok &&
          el0_context_get_fault(id, &fault) &&
          fault.frame.elr == (uintptr_t)cases[n].pc &&
          fault.frame.esr == cases[n].syndrome,
          "unsupported SVC or unexpected fault contained", id);
      no_request(id);
      check(!syscall_resume(id), "faulted context cannot resume", id);
      if (!step(1U - id, 0))
        return false;
    }
  }
  return true;
}

void cmd_syscall(const char *args) {
  if (!console_arg_command(&args, "test")) {
    console_puts("Usage: syscall test\n");
    return;
  }
  const mmu_address_space_t *kernel = mmu_kernel_address_space();
  if (el0_test_active() || !mmu_enabled() || !mmu_user_mappings_ready() ||
      !kernel || mmu_current_root() != kernel->root_physical) {
    console_puts("System-call test refused: require idle kernel mappings.\n");
    return;
  }
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    el0_context_info_t info;
    if (!el0_context_get_info(id, &info) || info.state != EL0_CONTEXT_EMPTY) {
      console_puts("System-call test refused: both contexts must be EMPTY; "
          "reset workloads explicitly.\n");
      return;
    }
  }
  checks = failures = call_number = 0;
  mmu_get_info(&kernel_mmu);
  const char *names[] = {"independent", "interleaved", "lifecycle", "faults"};
  for (unsigned int group = 0; group < 4; group++) {
    phase = names[group];
    call_number = 0;
    unsigned int before = failures;
    bool ok = group < 2 ? workloads(group == 1) :
        group == 2 ? lifecycle() : faults();
    if (group == 1 && ok) {
      no_request(0); // Completed EXITED contexts retain no request.
      no_request(1);
    }
    check(ok, "complete diagnostic group", 0);
    console_printf("System-call %s: %s\n", phase,
        failures == before ? "PASS" : "FAIL");
    if (!reset() || !ok)
      break;
  }
  phase = "cleanup";
  idle();
  if (mmu_current_root() != kernel->root_physical)
    check(mmu_restore_kernel_space(), "restore idle root after failure", 0);
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    if (el0_context_syscall_owned(id))
      check(el0_context_syscall_complete(id, SYSCALL_EINVAL, 0),
          "end test-owned service claim after failure", id);
  }
  reset();
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    el0_context_info_t info;
    check(el0_context_get_info(id, &info) && info.state == EL0_CONTEXT_EMPTY,
        "test-owned slot left EMPTY", id);
  }
  console_puts("RUNNING/active-transition guards and unowned/EL1/SError "
      "fatal paths: source-inspected only.\n");
  console_printf("System-call test: %s (%u checks, %u failures)\n",
      failures ? "FAIL" : "PASS", checks, failures);
}
