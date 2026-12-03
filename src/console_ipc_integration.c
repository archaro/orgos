#include "console.h"
#include "ipc_client_diag.h"
#include "ipc_abi.h"
#include "el0_context_diag.h"
#include "el0_test.h"
#include "kernel_address.h"
#include "string.h"
#include "syscall.h"
#include "syscall_abi.h"
#include "user_memory.h"

extern const char ipc_client_program[], ipc_client_resume[];
extern const char ipc_client_exit_resume[], ipc_client_fault[];

#define ARENA_VA (EL0_STACK_VA + IPC_CLIENT_ARENA)
#define REQUEST_VA (ARENA_VA + 17)
#define REPLY_VA (ARENA_VA + IPC_CLIENT_REPLY_OFFSET)
#define ECHO_ARGS(request, length, reply, capacity) \
  {IPC_ENDPOINT_ECHO, IPC_ECHO, request, length, reply, capacity}
static const ipc_client_vector_t vectors[] = {
  {ECHO_ARGS(REQUEST_VA, 1, REPLY_VA, 1), 0, 1},
  {ECHO_ARGS(REQUEST_VA, 13, REPLY_VA, 32), 0, 13},
  {ECHO_ARGS(REQUEST_VA, 37, REPLY_VA, 37), 0, 37},
  {ECHO_ARGS(REQUEST_VA, 256, REPLY_VA, 256), 0, 256},
  {ECHO_ARGS(REQUEST_VA, 7, REPLY_VA, 32), 0, 7},
  {ECHO_ARGS(0, 0, 0, 0), 0, 0},
  {ECHO_ARGS(0, 0, REPLY_VA, 32), 0, 0},
  {ECHO_ARGS(REQUEST_VA, 37, REQUEST_VA, 37), 0, 37},
  {ECHO_ARGS(REQUEST_VA, 37, REQUEST_VA + 5, 50), 0, 37},
  {ECHO_ARGS(ARENA_VA + 1, 13, REPLY_VA, 17), 0, 13},
  {{IPC_ENDPOINT_ECHO, 1, REQUEST_VA, 8, REPLY_VA, 32}, SYSCALL_ENOSYS, 0},
  {{IPC_ENDPOINT_ECHO, 1ULL << 32, REQUEST_VA, 8, REPLY_VA, 32},
    SYSCALL_ENOSYS, 0},
  {ECHO_ARGS(REQUEST_VA, 0, REPLY_VA, 32), SYSCALL_EINVAL, 0},
  {ECHO_ARGS(REQUEST_VA, 8, REPLY_VA, 0), SYSCALL_EINVAL, 0},
  {ECHO_ARGS(0, 8, REPLY_VA, 32), SYSCALL_EFAULT, 0},
  {ECHO_ARGS(REQUEST_VA, 8, 0, 32), SYSCALL_EFAULT, 0},
  {ECHO_ARGS(REQUEST_VA, 1, EL0_STACK_TOP - 1, 2), SYSCALL_EFAULT, 0},
  {ECHO_ARGS(0, 8, REPLY_VA, 32), SYSCALL_EFAULT, 0}, // Own PA patched below.
  {ECHO_ARGS(REQUEST_VA, 8, 0, 32), SYSCALL_EFAULT, 0}, // Peer PA.
  {ECHO_ARGS(KERNEL_BASE, 8, REPLY_VA, 32), SYSCALL_EFAULT, 0},
  {ECHO_ARGS(REQUEST_VA, 257, REPLY_VA, 32), SYSCALL_EMSGSIZE, 0},
  {ECHO_ARGS(REQUEST_VA, 8, REPLY_VA, 257), SYSCALL_EMSGSIZE, 0},
  {ECHO_ARGS(REQUEST_VA, (1ULL << 32) | 1, REPLY_VA, 32),
    SYSCALL_EMSGSIZE, 0},
  {{0, 0, REQUEST_VA, 8, REPLY_VA, 32}, SYSCALL_ENOENT, 0},
  {{2, 0, REQUEST_VA, 8, REPLY_VA, 32}, SYSCALL_ENOENT, 0},
  {{(1ULL << 32) | IPC_ENDPOINT_ECHO, IPC_ECHO, REQUEST_VA, 8, REPLY_VA, 32},
    SYSCALL_ENOENT, 0},
  {ECHO_ARGS(REQUEST_VA, 37, REPLY_VA, 36), SYSCALL_ENOBUFS, 0},
  {ECHO_ARGS(REQUEST_VA, 1, 0, 0), SYSCALL_ENOBUFS, 0},
  {ECHO_ARGS(REQUEST_VA, 8, REPLY_VA, (1ULL << 32) | 1),
    SYSCALL_EMSGSIZE, 0},
  {ECHO_ARGS(EL0_STACK_TOP - 1, 2, REPLY_VA, 32), SYSCALL_EFAULT, 0},
  {ECHO_ARGS(REQUEST_VA, 5, REPLY_VA, 17), 0, 5}
};
#undef ECHO_ARGS

_Static_assert(sizeof(vectors) / sizeof(vectors[0]) == IPC_CLIENT_CASES,
    "client case count");
_Static_assert(IPC_CLIENT_CASES < 64, "client verification bitmap");
_Static_assert(sizeof(ipc_client_vector_t) == IPC_CLIENT_ROW_BYTES &&
    offsetof(ipc_client_vector_t, status) == 48 &&
    offsetof(ipc_client_vector_t, length) == 56, "client row offsets");
_Static_assert(sizeof(ipc_client_record_t) == 128 &&
    offsetof(ipc_client_record_t, reserved) == 96, "client record size");
#define RECORD_OFFSET(field, name) \
  _Static_assert(IPC_CLIENT_RECORD + offsetof(ipc_client_record_t, field) \
      == IPC_CLIENT_##name, "client record offset: " #field)
RECORD_OFFSET(index, INDEX);
RECORD_OFFSET(completed, COMPLETED);
RECORD_OFFSET(failure, FAILURE);
RECORD_OFFSET(detail, DETAIL);
RECORD_OFFSET(done, DONE);
RECORD_OFFSET(seed, SEED);
RECORD_OFFSET(base_seed, BASE_SEED);
RECORD_OFFSET(fault_after, FAULT_AFTER);
RECORD_OFFSET(verified, VERIFIED);
RECORD_OFFSET(continuations, CONTINUATIONS);
RECORD_OFFSET(status, STATUS);
RECORD_OFFSET(length, LENGTH);
#undef RECORD_OFFSET
_Static_assert(IPC_CLIENT_AFTER + IPC_CLIENT_SNAPSHOT_BYTES <=
    IPC_CLIENT_BEFORE && IPC_CLIENT_BEFORE + IPC_CLIENT_SNAPSHOT_BYTES <=
    IPC_CLIENT_TEMPLATE &&
    IPC_CLIENT_TEMPLATE + 31 * 8 <= IPC_CLIENT_RECORD &&
    IPC_CLIENT_RECORD + sizeof(ipc_client_record_t) <= IPC_CLIENT_TABLE &&
    IPC_CLIENT_TABLE + sizeof(vectors) <= IPC_CLIENT_EXPECTED &&
    IPC_CLIENT_EXPECTED + IPC_CLIENT_ARENA_BYTES <= IPC_CLIENT_ARENA &&
    IPC_CLIENT_ARENA + IPC_CLIENT_ARENA_BYTES == 4096,
    "client private page extents");

// Test oracles only; whole-page buffers never occupy the EL1 stack.
static unsigned char image[4096], page[4096], peer_page[4096];
static unsigned char arena[IPC_CLIENT_ARENA_BYTES], staged[IPC_MAX_REQUEST];
static exception_frame_t previous[EL0_CONTEXT_COUNT];
static unsigned int next[EL0_CONTEXT_COUNT], fault_after[EL0_CONTEXT_COUNT];
static unsigned int checks, failures, steps, current_case;
static const char *phase;
static mmu_info_t kernel_mmu;

static void check(bool ok, const char *what, unsigned int id) {
  checks++;
  if (!ok) {
    failures++;
    console_printf("IPC integration FAIL: %s, context %u, case %u, %s\n",
        phase, id, current_case, what);
  }
}

static bool idle(void) {
  mmu_info_t now;
  mmu_get_info(&now);
  bool ok = mmu_kernel_valid() && now.ttbr0 == kernel_mmu.ttbr0 &&
      now.ttbr1 == kernel_mmu.ttbr1 && now.sctlr == kernel_mmu.sctlr &&
      now.tcr == kernel_mmu.tcr && now.mair == kernel_mmu.mair;
  check(ok, "idle TTBR0 and pinned kernel environment", 0);
  return ok;
}

static uint64_t pattern(unsigned int id, unsigned int reg) {
  return 0x9abc567812340100ULL + ((uint64_t)id << 32) + reg;
}

static uint64_t seed(unsigned int id, unsigned int n) {
  uint64_t base = 0x31U + id * 0x60U;
  return n == IPC_CLIENT_DERIVED_CASE ? ((base + 17 * 17) & 255) ^ 0x5a :
      base + n * 7U;
}

static ipc_client_vector_t vector(unsigned int id, unsigned int n) {
  ipc_client_vector_t v = vectors[n];
  if (n == 17)
    v.arguments[2] = el0_stack_physical(id);
  if (n == 18)
    v.arguments[4] = el0_stack_physical(1U - id);
  return v;
}

static void make_image(unsigned int id) {
  memset(image, 0xa5, sizeof(image));
  for (unsigned int reg = 0; reg < 31; reg++) {
    uint64_t value = pattern(id, reg);
    memcpy(image + IPC_CLIENT_TEMPLATE + reg * 8, &value, sizeof(value));
  }
  ipc_client_record_t record = {.base_seed = seed(id, 0),
    .fault_after = fault_after[id]};
  memcpy(image + IPC_CLIENT_RECORD, &record, sizeof(record));
  for (unsigned int n = 0; n < IPC_CLIENT_CASES; n++) {
    ipc_client_vector_t v = vector(id, n);
    memcpy(image + IPC_CLIENT_TABLE + n * sizeof(v), &v, sizeof(v));
  }
}

static bool start(unsigned int id, unsigned int fault_count) {
  fault_after[id] = fault_count;
  next[id] = 0;
  previous[id] = (exception_frame_t){0};
  exception_frame_t initial = {.elr = (uintptr_t)ipc_client_program,
    .sp = EL0_STACK_TOP, .sp_el0 = EL0_STACK_TOP, .spsr = 0xa0000000ULL};
  for (unsigned int reg = 0; reg < 31; reg++)
    initial.x[reg] = pattern(id, reg);
  bool ok = el0_context_start(id, &initial);
  if (ok) {
    make_image(id);
    ok = user_memory_copy_to(id, EL0_STACK_VA, image, sizeof(image));
  }
  check(ok, "admit and seed test-owned client", id);
  return ok;
}

static bool same_info(const el0_context_info_t *a,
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
      a->stack_mapping.checked == b->stack_mapping.checked &&
      a->stack_mapping.valid == b->stack_mapping.valid;
}

static bool enter(unsigned int id) {
  if (steps >= IPC_CLIENT_MAX_STEPS) {
    check(false, "strict total foreground step limit", id);
    return false;
  }
  unsigned int peer = 1U - id;
  el0_context_info_t before, after;
  exception_frame_t old_frame, new_frame;
  el0_context_get_info(peer, &before);
  bool old_valid = el0_context_get_frame(peer, &old_frame);
  memcpy(peer_page, el0_stack_backing(peer), sizeof(peer_page));
  steps++;
  bool ok = syscall_resume(id); // Sole request service/entry path.
  el0_context_get_info(peer, &after);
  bool new_valid = el0_context_get_frame(peer, &new_frame);
  bool preserved = same_info(&before, &after) && old_valid == new_valid &&
      memcmp(&old_frame, &new_frame, sizeof(old_frame)) == 0 &&
      memcmp(peer_page, el0_stack_backing(peer), sizeof(peer_page)) == 0;
  check(preserved, "entire inactive peer page/frame/lifecycle preserved", id);
  check(ok, "production foreground entry/dispatch/completion", id);
  return idle() && ok && preserved;
}

static uint64_t word(unsigned int offset) {
  uint64_t result;
  memcpy(&result, page + offset, sizeof(result));
  return result;
}

static void failure_record(unsigned int id) {
  ipc_client_record_t record;
  memcpy(&record, (const unsigned char *)el0_stack_backing(id) +
      IPC_CLIENT_RECORD, sizeof(record));
  console_printf("  Client record: case=%llu completed=%llu kind=%llu "
      "detail=%llu\n", (unsigned long long)record.index,
      (unsigned long long)record.completed, (unsigned long long)record.failure,
      (unsigned long long)record.detail);
}

static void expected_arena(unsigned int id, unsigned int n) {
  uint64_t value = seed(id, n);
  for (unsigned int i = 0; i < sizeof(arena); i++)
    arena[i] = (i & 7U) == 0 ? 0 : (unsigned char)(value + i * 17U);
  ipc_client_vector_t v = vector(id, n);
  if (v.status == SYSCALL_OK && v.length) {
    memcpy(staged, arena + (v.arguments[2] - ARENA_VA), (size_t)v.length);
    memcpy(arena + (v.arguments[4] - ARENA_VA), staged, (size_t)v.length);
  }
}

static void inspect(unsigned int id, unsigned int completed,
    unsigned int data_case, bool done) {
  // Fixed reserved backing by trusted ID, including EXITED/FAULTED.
  // Never derive an inspection pointer from user SP or a register.
  memcpy(page, el0_stack_backing(id), sizeof(page));
  ipc_client_record_t record;
  memcpy(&record, page + IPC_CLIENT_RECORD, sizeof(record));
  check(record.index == completed && record.completed == completed &&
      record.continuations == completed &&
      record.verified == ((1ULL << completed) - 1) && !record.failure &&
      !record.detail &&
      record.done == (done ? IPC_CLIENT_DONE_VALUE : 0),
      "client case count, verification bitmap, continuation and termination",
      id);
  if (record.failure)
    console_printf("  Client failure kind=%llu detail=%llu\n",
        (unsigned long long)record.failure, (unsigned long long)record.detail);
  check(record.seed == seed(id, data_case) &&
      record.base_seed == seed(id, 0) && record.fault_after == fault_after[id],
      "client-generated and reply-derived data seed", id);
  ipc_client_vector_t last = vector(id, completed ? completed - 1 : 0);
  check(record.status == (completed ? (uint64_t)last.status : 0) &&
      record.length == (completed ? last.length : 0),
      "EL0-observed status and length", id);
  expected_arena(id, data_case);
  check(memcmp(arena, page + IPC_CLIENT_ARENA, sizeof(arena)) == 0 &&
      memcmp(arena, page + IPC_CLIENT_EXPECTED, sizeof(arena)) == 0,
      "independent reply/guard/error/unused-capacity oracle", id);
  make_image(id);
  const unsigned int guards[][2] = {
    {IPC_CLIENT_SNAPSHOT_BYTES, IPC_CLIENT_BEFORE},
    {IPC_CLIENT_BEFORE + IPC_CLIENT_SNAPSHOT_BYTES, IPC_CLIENT_RECORD},
    {IPC_CLIENT_RECORD + offsetof(ipc_client_record_t, reserved),
      IPC_CLIENT_EXPECTED}
  };
  for (unsigned int i = 0; i < sizeof(guards) / sizeof(guards[0]); i++)
    check(memcmp(page + guards[i][0], image + guards[i][0],
        guards[i][1] - guards[i][0]) == 0,
        "immutable vector/template and surrounding metadata guards", id);
  ipc_client_vector_t v = vector(id, data_case);
  for (unsigned int reg = 0; reg < 31; reg++) {
    uint64_t value = reg < 6 ? v.arguments[reg] :
        reg == 8 ? SYSCALL_IPC_CALL : pattern(id, reg);
    check(word(IPC_CLIENT_BEFORE + reg * 8) == value,
        "known pre-SVC argument/register pattern", id);
  }
  check(word(IPC_CLIENT_BEFORE + IPC_CLIENT_NZCV) == 0xa0000000ULL &&
      word(IPC_CLIENT_BEFORE + IPC_CLIENT_SP) == EL0_STACK_VA,
      "pre-SVC NZCV/SP snapshot", id);
  if (completed) {
    check(memcmp(page + IPC_CLIENT_AFTER, previous[id].x,
        sizeof(previous[id].x)) == 0 &&
        word(IPC_CLIENT_AFTER + IPC_CLIENT_NZCV) == 0xa0000000ULL &&
        word(IPC_CLIENT_AFTER + IPC_CLIENT_SP) == EL0_STACK_VA,
        "actual resumed x0-x30/NZCV/SP before scratch use", id);
  } else {
    check(memcmp(page, image, IPC_CLIENT_SNAPSHOT_BYTES) == 0,
        "no premature continuation before first completed call", id);
  }
}

static bool step(unsigned int id, bool fault) {
  unsigned int n = next[id];
  unsigned int before = failures;
  current_case = n;
  if (n > IPC_CLIENT_CASES) {
    check(false, "per-client foreground step limit", id);
    return false;
  }
  if (!enter(id))
    return false;
  el0_context_info_t info;
  exception_frame_t frame;
  el0_context_get_info(id, &info);
  el0_context_get_frame(id, &frame);
  bool done = n == IPC_CLIENT_CASES;
  el0_context_state_t state = fault ? EL0_CONTEXT_FAULTED :
      done ? EL0_CONTEXT_EXITED : EL0_CONTEXT_YIELDED;
  const mmu_address_space_t *space = mmu_context_address_space(id);
  bool ok = space && info.state == state && info.resumptions == n + 1U &&
      !info.yields && !info.kernel_failures && info.address_space_ok &&
      info.stack_mapping.valid &&
      info.address_space_root == space->root_physical &&
      info.entered_root == space->root_physical &&
      info.trapped_root == space->root_physical &&
      info.restored_root == kernel_mmu.ttbr0 &&
      info.physical_stack == el0_stack_physical(id) &&
      info.virtual_stack == EL0_STACK_VA &&
      frame.sp == EL0_STACK_VA && frame.sp_el0 == EL0_STACK_VA &&
      (frame.spsr & ~0xf0000000ULL) == info.expected_daif &&
      !el0_context_syscall_owned(0) && !el0_context_syscall_owned(1);
  check(ok, "lifecycle, roots, SP/PSTATE and released service claim", id);
  if (!ok) {
    failure_record(id);
    return false;
  }
  if (fault) {
    el0_context_fault_t record;
    check(info.result == 0 && frame.elr == (uintptr_t)ipc_client_fault &&
        frame.esr == 0xf2000000ULL && el0_context_get_fault(id, &record) &&
        record.context_id == id && !record.far_valid &&
        memcmp(&record.frame, &frame, sizeof(frame)) == 0,
        "owned BRK site/syndrome/fault identity", id);
  } else if (done) {
    check(info.result == 42 && frame.x[0] == 42 &&
        frame.elr == (uintptr_t)ipc_client_exit_resume,
        "exact normal exit site and result", id);
  } else {
    ipc_client_vector_t v = vector(id, n);
    ok = info.result == 0 && frame.elr == (uintptr_t)ipc_client_resume &&
        frame.spsr == (0xa0000000ULL | info.expected_daif);
    check(ok, "following-SVC instruction and complete saved PSTATE", id);
    if (!ok)
      return false;
    check(frame.x[0] == (uint64_t)v.status && frame.x[1] == v.length,
        "production completion status/length", id);
    for (unsigned int reg = 2; reg < 31; reg++) {
      uint64_t value = reg < 6 ? v.arguments[reg] :
          reg == 8 ? SYSCALL_IPC_CALL : pattern(id, reg);
      check(frame.x[reg] == value, "saved non-result register preserved", id);
    }
  }
  inspect(id, n, fault || done ? n - 1 : n, done);
  if (!fault && !done)
    previous[id] = frame;
  next[id]++;
  return failures == before;
}

static bool reset(void) {
  bool ok = true;
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    if (el0_context_syscall_owned(id)) {
      check(false, "unexpected claim at diagnostic cleanup", id);
      ok &= el0_context_syscall_complete(id, SYSCALL_EINVAL, 0);
    }
    bool cleared = el0_context_diag_reset(id);
    check(cleared, "reset only test-owned context", id);
    ok &= cleared;
  }
  return ok;
}

static void summary(unsigned int id) {
  ipc_client_record_t record;
  memcpy(&record, (const unsigned char *)el0_stack_backing(id) +
      IPC_CLIENT_RECORD, sizeof(record));
  console_printf("  Client %u: %llu/%u verified, failures=%llu, normal=%s\n",
      id, (unsigned long long)record.completed, IPC_CLIENT_CASES,
      (unsigned long long)record.failure,
      record.done == IPC_CLIENT_DONE_VALUE ? "yes" : "no");
}

static bool rounds(void) {
  // Trusted counters select at most one bounded entry per client/round.
  // No scheduling policy is added to the execution mechanism.
  for (unsigned int n = 0; n <= IPC_CLIENT_CASES; n++) {
    for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
      if (next[id] <= IPC_CLIENT_CASES && !step(id, false))
        return false;
    }
  }
  bool done = next[0] == IPC_CLIENT_CASES + 1 &&
      next[1] == IPC_CLIENT_CASES + 1;
  check(done, "both independently completed bounded workloads", 0);
  summary(0);
  summary(1);
  return done;
}

static bool normal(unsigned int mode) {
  if (!start(0, 0) || !start(1, 0))
    return false;
  el0_context_info_t a, b;
  el0_context_get_info(0, &a);
  el0_context_get_info(1, &b);
  check(a.virtual_stack == b.virtual_stack &&
      a.physical_stack != b.physical_stack &&
      a.address_space_root != b.address_space_root,
      "identical user layout with distinct physical backings and roots", 0);
  if (mode == 0) {
    for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
      for (unsigned int n = 0; n <= IPC_CLIENT_CASES; n++) {
        if (!step(id, false))
          return false;
      }
      summary(id);
    }
    return true;
  }
  if (mode == 2) {
    if (!step(0, false) || !step(0, false) || !step(0, false) ||
        !step(1, false))
      return false;
  }
  return rounds();
}

static bool fault_isolation(unsigned int bad) {
  unsigned int peer = 1U - bad;
  if (!start(bad, 2) || !start(peer, 0))
    return false;
  for (unsigned int n = 0; n < 2; n++) {
    if (!step(bad, false) || !step(peer, false))
      return false;
  }
  if (!step(bad, true))
    return false;
  el0_context_fault_t fault, retained;
  el0_context_get_fault(bad, &fault);
  memcpy(peer_page, el0_stack_backing(bad), sizeof(peer_page));
  check(!syscall_resume(bad), "faulted client cannot resume", bad);
  check(el0_context_get_fault(bad, &retained) &&
      memcmp(&fault.frame, &retained.frame, sizeof(fault.frame)) == 0 &&
      memcmp(peer_page, el0_stack_backing(bad), sizeof(peer_page)) == 0,
      "refused resume preserves fault and backing", bad);
  if (!step(peer, false) || !step(peer, false))
    return false;
  check(el0_context_get_fault(bad, &retained) &&
      memcmp(&fault.frame, &retained.frame, sizeof(fault.frame)) == 0,
      "fault record retained while peer continues IPC", bad);
  console_printf("  Client %u: contained BRK after 2 verified calls; "
      "peer continues.\n", bad);
  el0_context_info_t before, after;
  exception_frame_t frame;
  el0_context_get_info(peer, &before);
  memcpy(peer_page, el0_stack_backing(peer), sizeof(peer_page));
  bool ok = el0_context_diag_reset(bad) &&
      !el0_context_get_fault(bad, &retained) && start(bad, 0);
  check(ok, "fault reset and fresh IPC reuse", bad);
  el0_context_get_info(peer, &after);
  el0_context_get_frame(peer, &frame);
  check(same_info(&before, &after) &&
      memcmp(&frame, &previous[peer], sizeof(frame)) == 0 &&
      memcmp(peer_page, el0_stack_backing(peer), sizeof(peer_page)) == 0,
      "reset/reuse leaves communicating peer intact", bad);
  return ok && rounds();
}

static bool calibration(void) {
  if (!start(0, 0) || !step(0, false))
    return false;
  unsigned char byte = 0;
  bool ok = user_memory_copy_from(0, &byte, REPLY_VA, 1);
  if (ok) {
    byte ^= 1U;
    ok = user_memory_copy_to(0, REPLY_VA, &byte, 1);
  }
  check(ok, "inject one test-owned reply-byte error while quiescent", 0);
  if (!ok || !enter(0))
    return false;
  el0_context_info_t info;
  exception_frame_t frame;
  ipc_client_record_t record;
  el0_context_get_info(0, &info);
  el0_context_get_frame(0, &frame);
  memcpy(&record, (const unsigned char *)el0_stack_backing(0) +
      IPC_CLIENT_RECORD, sizeof(record));
  ok = info.state == EL0_CONTEXT_EXITED && info.result == 1 &&
      info.resumptions == 2 && !info.yields && !info.kernel_failures &&
      info.address_space_ok && frame.x[0] == 1 &&
      frame.elr == (uintptr_t)ipc_client_exit_resume &&
      record.failure == IPC_CLIENT_FAIL_BYTES &&
      record.detail == IPC_CLIENT_REPLY_OFFSET && !record.done &&
      !record.completed && !record.index && !record.verified &&
      record.continuations == 1 && record.status == 0 && record.length == 1;
  check(ok, "EL0 verifier detects corruption and cannot report PASS", 0);
  memcpy(page, el0_stack_backing(0), sizeof(page));
  expected_arena(0, 0);
  arena[IPC_CLIENT_REPLY_OFFSET] ^= 1U;
  check(memcmp(arena, page + IPC_CLIENT_ARENA, sizeof(arena)) == 0 &&
      memcmp(page + IPC_CLIENT_AFTER, previous[0].x,
          sizeof(previous[0].x)) == 0,
      "calibration consumed real return registers and only injected damage",
      0);
  console_puts("  Client verifier calibration: injected reply corruption "
      "must be detected.\n");
  return ok;
}

void ipc_client_integration(void) {
  const mmu_address_space_t *kernel = mmu_kernel_address_space();
  if (el0_test_active() || !mmu_enabled() || !mmu_user_mappings_ready() ||
      !kernel || mmu_current_root() != kernel->root_physical) {
    console_puts("IPC integration refused: require idle kernel mappings.\n");
    return;
  }
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    el0_context_info_t info;
    if (!el0_context_get_info(id, &info) || info.state != EL0_CONTEXT_EMPTY) {
      console_puts("IPC integration refused: both contexts must be EMPTY; "
          "reset workloads explicitly.\n");
      return;
    }
  }
  checks = failures = steps = current_case = 0;
  mmu_get_info(&kernel_mmu);
  const char *names[] = {"independent", "interleaved", "asymmetric",
    "fault context 0/reuse", "fault context 1/reuse", "verifier calibration"};
  bool complete = true;
  for (unsigned int group = 0; group < 6; group++) {
    phase = names[group];
    current_case = 0;
    unsigned int before = failures;
    bool ok = group < 3 ? normal(group) :
        group < 5 ? fault_isolation(group - 3) : calibration();
    check(ok, "complete integration scenario", 0);
    console_printf("IPC integration %s: %s\n", phase,
        failures == before ? "PASS" : "FAIL");
    bool cleaned = reset();
    if (!ok || failures != before || !cleaned) {
      complete = false;
      break;
    }
  }
  phase = "cleanup";
  if (complete)
    check(steps == IPC_CLIENT_MAX_STEPS,
        "all intended bounded foreground steps executed", 0);
  reset();
  idle();
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    el0_context_info_t info;
    check(el0_context_get_info(id, &info) && info.state == EL0_CONTEXT_EMPTY &&
        !el0_context_syscall_owned(id), "EMPTY with no remaining claim", id);
  }
  console_printf("IPC integration register/state, reply/error/guard, "
      "peer isolation and idle checks: %s\n", failures ? "FAIL" : "PASS");
  console_printf("IPC integration test: %s (%u/%u steps, %u checks, "
      "%u failures)\n", failures ? "FAIL" : "PASS", steps,
      IPC_CLIENT_MAX_STEPS, checks, failures);
}
