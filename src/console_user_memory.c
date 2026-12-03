#include "console.h"
#include "console_args.h"
#include "console_commands.h"
#include "el0_context_diag.h"
#include "el0_diag_support.h"
#include "kernel_address.h"
#include "string.h"
#include "user_memory.h"

extern char __el0_text_start[];

#define PAGE_BYTES ((size_t)(EL0_STACK_TOP - EL0_STACK_VA))

// Fixed test storage, never the small foreground stack. Snapshots are test
// oracles only; the public memory mechanism owns no duplicate lifecycle.
static unsigned char expected[EL0_CONTEXT_COUNT][PAGE_BYTES];
static unsigned char observed[PAGE_BYTES + 16U];
static el0_context_info_t saved_info[EL0_CONTEXT_COUNT];
static exception_frame_t saved_frame[EL0_CONTEXT_COUNT];
static mmu_info_t saved_mmu;
static unsigned int checks, failures;
static const char *phase;

static void check(bool ok, const char *what, unsigned int id) {
  checks++;
  if (!ok) {
    failures++;
    console_printf("usermem FAIL: %s, context %u, %s\n", phase, id, what);
  }
}

static bool filled(const unsigned char *bytes, size_t size,
    unsigned char value) {
  for (size_t i = 0; i < size; i++) {
    if (bytes[i] != value)
      return false;
  }
  return true;
}

static void roots_unchanged(void) {
  mmu_info_t now;
  mmu_get_info(&now);
  check(el0_diag_same_mappings(&now, &saved_mmu),
      "translation registers preserved", 0);
}

static void snapshot(void) {
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    el0_context_get_info(id, &saved_info[id]);
    el0_context_get_frame(id, &saved_frame[id]);
    memcpy(expected[id], el0_stack_backing(id), PAGE_BYTES);
  }
}

static void unchanged(void) {
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    el0_context_info_t now;
    exception_frame_t frame;
    el0_context_get_info(id, &now);
    bool has_frame = el0_context_get_frame(id, &frame);
    check(el0_diag_same_context(&now, &saved_info[id]),
        "lifecycle preserved", id);
    check(has_frame == (saved_info[id].state != EL0_CONTEXT_EMPTY) &&
        memcmp(&frame, &saved_frame[id], sizeof(frame)) == 0,
        "saved frame/fault preserved", id);
    // Known test-owned storage, also checks inaccessible lifecycle states.
    check(memcmp(expected[id], el0_stack_backing(id), PAGE_BYTES) == 0,
        "both backing pages preserved", id);
  }
  roots_unchanged();
}

static void reject(unsigned int id, vaddr_t address, size_t length,
    const char *name) {
  unsigned int before = failures;
  check(!user_memory_validate(id, address, length, USER_MEMORY_READ),
      "reject read validation", id);
  check(!user_memory_validate(id, address, length, USER_MEMORY_WRITE),
      "reject write validation", id);
  memset(observed, 0xa7, sizeof(observed));
  check(!user_memory_copy_from(id, observed, address, length),
      "reject copy from", id);
  check(filled(observed, sizeof(observed), 0xa7),
      "rejected read destination preserved", id);
  memset(observed, 0xd3, sizeof(observed));
  check(!user_memory_copy_to(id, address, observed, length),
      "reject copy to", id);
  check(filled(observed, sizeof(observed), 0xd3),
      "rejected write source preserved", id);
  unchanged();
  if (failures != before)
    console_printf("  Rejection case: %s\n", name);
}

static void negative_ranges(void) {
  snapshot();
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    const struct {
      vaddr_t address;
      size_t length;
      const char *name;
    } cases[] = {
      {EL0_STACK_VA, 0, "zero length"},
      {EL0_STACK_VA - 1, 1, "below base"},
      {EL0_STACK_VA - 1, 2, "below into region"},
      {EL0_STACK_TOP, 1, "exclusive end"},
      {EL0_STACK_TOP + 1, 1, "above end"},
      {EL0_STACK_TOP - 1, 2, "upper crossing"},
      {EL0_STACK_VA, PAGE_BYTES + 1, "oversized"},
      {EL0_STACK_VA + 1, PAGE_BYTES, "offset oversized"},
      {EL0_STACK_VA, SIZE_MAX, "SIZE_MAX"},
      {UINT64_MAX, 1, "maximum VA"},
      {UINT64_MAX - 3, 8, "wrapping range"},
      {0, 1, "zero address"},
      {(uintptr_t)__el0_text_start, 1, "shared executable page"},
      {EL0_APP_TEXT_VA, 1, "application executable mapping"},
      {EL0_APP_RODATA_VA, 1, "application constant mapping"},
      {EL0_APP_DATA_VA, 1, "application private data mapping"},
      {el0_stack_physical(id), 1, "own physical alias"},
      {el0_stack_physical(1U - id), 1, "peer physical alias"},
      {KERNEL_BASE, 1, "kernel high base"},
      {(uintptr_t)expected, 1, "kernel high buffer"},
      {0x80000, 1, "kernel physical address"},
      {0xfe000000, 1, "device physical address"},
      {KERNEL_BASE + 0xfe000000, 1, "device high address"},
      {0x600000000, 1, "PCIe device address"},
      {EL0_STACK_TOP + PAGE_BYTES, 1, "unmapped user address"}
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
      reject(id, cases[i].address, cases[i].length, cases[i].name);
    check(!user_memory_validate(id, EL0_STACK_VA, 1,
        (user_memory_access_t)2), "invalid access 2", id);
    check(!user_memory_validate(id, EL0_STACK_VA, 1,
        (user_memory_access_t)-1), "invalid access -1", id);
    check(!user_memory_copy_from(id, NULL, EL0_STACK_VA, 1),
        "NULL destination", id);
    check(!user_memory_copy_to(id, EL0_STACK_VA, NULL, 1),
        "NULL source", id);
    unchanged();
  }
  reject(EL0_CONTEXT_COUNT, EL0_STACK_VA, 1, "invalid context count");
  reject(UINT32_MAX, EL0_STACK_VA, 1, "invalid context maximum");
}

static void positive(void) {
  snapshot();
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    for (size_t i = 0; i < PAGE_BYTES; i++)
      expected[id][i] = (unsigned char)(0x31U + id * 0x5bU + i * 17U +
          (i >> 8));
    check(user_memory_validate(id, EL0_STACK_VA, PAGE_BYTES,
        USER_MEMORY_READ), "validate whole page read", id);
    check(user_memory_validate(id, EL0_STACK_VA, PAGE_BYTES,
        USER_MEMORY_WRITE), "validate whole page write", id);
    check(user_memory_copy_to(id, EL0_STACK_VA, expected[id], PAGE_BYTES),
        "write whole page", id);
  }
  // Both pages are populated before either is read: identical VA, distinct
  // expected patterns. A wrong backing selection cannot pass both checks.
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    memset(observed, 0xa7, sizeof(observed));
    check(user_memory_copy_from(id, observed, EL0_STACK_VA, PAGE_BYTES),
        "read whole page", id);
    check(memcmp(observed, expected[id], PAGE_BYTES) == 0 &&
        filled(observed + PAGE_BYTES, 16, 0xa7), "whole page/guard", id);
    const size_t offsets[] = {0, PAGE_BYTES - 1, 3};
    const size_t lengths[] = {1, 1, 13};
    for (unsigned int n = 0; n < 3; n++) {
      size_t offset = offsets[n], length = lengths[n];
      memset(observed, 0xa7, sizeof(observed));
      check(user_memory_validate(id, EL0_STACK_VA + offset, length,
          USER_MEMORY_READ), "validate byte/unaligned read", id);
      check(user_memory_validate(id, EL0_STACK_VA + offset, length,
          USER_MEMORY_WRITE), "validate byte/unaligned write", id);
      check(user_memory_copy_from(id, observed + 7, EL0_STACK_VA + offset,
          length), "read byte/unaligned", id);
      check(filled(observed, 7, 0xa7) &&
          memcmp(observed + 7, expected[id] + offset, length) == 0 &&
          filled(observed + 7 + length,
              sizeof(observed) - 7 - length, 0xa7),
          "partial read guards", id);
      memset(observed, 0xc5U + id, sizeof(observed));
      check(user_memory_copy_to(id, EL0_STACK_VA + offset, observed + 7,
          length), "write byte/unaligned", id);
      memset(expected[id] + offset, 0xc5U + id, length);
      check(filled(observed, sizeof(observed), 0xc5U + id),
          "write source preserved", id);
      // Whole-page comparison includes every byte outside the write.
      unchanged();
    }
  }
  unchanged();
}

static bool reset_all(void) {
  bool ok = true;
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    bool reset = el0_context_reset(id);
    check(reset, "reset owned context", id);
    if (!reset)
      ok = false;
  }
  return ok;
}

// Reset before every fresh workload; never resume a stack modified above.
static bool prepare(el0_context_state_t state) {
  if (!reset_all())
    return false;
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    bool ok = el0_context_diag_start(id, state == EL0_CONTEXT_FAULTED ?
        EL0_CONTEXT_DIAG_FAULT : EL0_CONTEXT_DIAG_NORMAL);
    check(ok, "start owned context", id);
    if (!ok)
      return false;
    unsigned int slices = state == EL0_CONTEXT_YIELDED ? 1U :
        state == EL0_CONTEXT_EXITED ? EL0_CONTEXT_SLICES :
        state == EL0_CONTEXT_FAULTED ? 2U : 0U;
    for (unsigned int n = 0; n < slices; n++) {
      ok = el0_context_diag_resume(id);
      check(ok, "resume intact diagnostic payload", id);
      if (!ok)
        return false;
    }
    el0_context_diag_info_t info;
    el0_context_diag_get_info(id, &info);
    ok = info.execution.state == state && !info.context_failures &&
        !info.execution.kernel_failures && info.stack_ok &&
        (state != EL0_CONTEXT_EXITED || info.passed) &&
        (state != EL0_CONTEXT_FAULTED || info.fault_test_passed);
    check(ok, "expected test lifecycle/result", id);
    if (!ok)
      return false;
  }
  roots_unchanged();
  return true;
}

static void inactive(void) {
  snapshot();
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++)
    reject(id, EL0_STACK_VA, PAGE_BYTES, "inactive lifecycle");
}

// A generic workload must never inherit a calculation diagnostic verdict,
// even when it starts at the same code address in the same slot.
static void diagnostic_identity(unsigned int id) {
  if (!reset_all())
    return;
  bool ok = el0_context_diag_start(id, EL0_CONTEXT_DIAG_NORMAL);
  for (unsigned int n = 0; ok && n < EL0_CONTEXT_SLICES; n++)
    ok = el0_context_diag_resume(id);
  el0_context_diag_info_t diagnostic;
  ok = el0_context_diag_get_info(id, &diagnostic) && ok &&
      diagnostic.applicable && diagnostic.passed;
  check(ok, "calculation verdict belongs to completed instance", id);
  if (!ok)
    return;
  uint64_t original = diagnostic.execution.instance;
  exception_frame_t initial = {.elr = (uintptr_t)__el0_text_start,
    .sp = EL0_STACK_TOP, .sp_el0 = EL0_STACK_TOP, .spsr = 0xa0000000ULL};
  ok = el0_context_start(id, &initial);
  check(ok, "generic start reuses EXITED slot directly", id);
  if (!ok)
    return;
  el0_context_info_t before, after;
  el0_context_get_info(id, &before);
  check(before.instance && before.instance != original,
      "reuse assigns a distinct instance", id);
  check(el0_context_diag_get_info(id, &diagnostic) &&
      !diagnostic.applicable && !diagnostic.passed && !diagnostic.stack_ok &&
      !diagnostic.fault_test && !diagnostic.context_failures,
      "generic instance has no inherited diagnostic verdict", id);
  check(!el0_context_diag_resume(id),
      "diagnostic resume refuses generic workload", id);
  check(!el0_context_start(id, &initial), "live start refused", id);
  el0_context_get_info(id, &after);
  check(el0_diag_same_context(&before, &after),
      "refused diagnostic resume/start preserve instance and state", id);
  ok = el0_context_reset(id);
  check(ok && el0_context_diag_get_info(id, &diagnostic) &&
      diagnostic.execution.state == EL0_CONTEXT_EMPTY &&
      !diagnostic.execution.instance && !diagnostic.applicable,
      "mechanism reset invalidates diagnostic association", id);
  if (!ok)
    return;
  ok = el0_context_diag_start(id, EL0_CONTEXT_DIAG_FAULT);
  check(ok && el0_context_diag_get_info(id, &diagnostic) &&
      diagnostic.applicable && diagnostic.fault_test && !diagnostic.passed &&
      diagnostic.execution.instance != before.instance,
      "fresh diagnostic establishes its own instance and variant", id);
}

static void run_test(void) {
  checks = failures = 0;
  phase = "EMPTY";
  mmu_get_info(&saved_mmu);
  inactive();
  phase = "READY";
  if (!prepare(EL0_CONTEXT_READY))
    goto cleanup;
  positive();
  negative_ranges();
  phase = "YIELDED";
  if (!prepare(EL0_CONTEXT_YIELDED))
    goto cleanup;
  positive();
  negative_ranges();
  phase = "EXITED";
  if (!prepare(EL0_CONTEXT_EXITED))
    goto cleanup;
  inactive();
  phase = "FAULTED";
  if (!prepare(EL0_CONTEXT_FAULTED))
    goto cleanup;
  inactive();
  phase = "reset/reuse";
  if (!reset_all())
    goto cleanup;
  inactive();
  snapshot();
  if (!el0_context_diag_start(0, EL0_CONTEXT_DIAG_NORMAL)) {
    check(false, "restart after reset", 0);
    goto cleanup;
  }
  memset(observed, 0xa7, sizeof(observed));
  check(user_memory_copy_from(0, observed, EL0_STACK_VA, PAGE_BYTES),
      "reused READY backing readable", 0);
  check(filled(observed, PAGE_BYTES, 0), "reused backing cleared", 0);
  // Refresh only the restarted slot's oracle; peer remains EMPTY.
  el0_context_get_info(0, &saved_info[0]);
  el0_context_get_frame(0, &saved_frame[0]);
  memset(expected[0], 0, PAGE_BYTES);
  reject(1, EL0_STACK_VA, 1, "peer remains inactive after reuse");
  phase = "diagnostic identity";
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++)
    diagnostic_identity(id);
cleanup:
  phase = "cleanup";
  reset_all();
  roots_unchanged();
  // Recovery must not hide a failed assertion. No copy changes TTBR0.
  const mmu_address_space_t *kernel = mmu_kernel_address_space();
  if (!kernel || mmu_current_root() != kernel->root_physical)
    check(mmu_restore_kernel_space(), "restore idle root after failure", 0);
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    el0_context_info_t info;
    check(el0_context_get_info(id, &info) && info.state == EL0_CONTEXT_EMPTY,
        "test slot left EMPTY", id);
  }
  console_puts("RUNNING/active-transition rejection: source-inspected only; "
      "no transient test hook.\n");
  console_printf("User-memory test: %s (%u checks, %u failures)\n",
      failures ? "FAIL" : "PASS", checks, failures);
}

void cmd_usermem(const char *args) {
  if (!console_arg_command(&args, "test")) {
    console_puts("Usage: usermem test\n");
    return;
  }
  if (!el0_diag_idle_ready()) {
    console_puts("User-memory test refused: require idle kernel mappings.\n");
    return;
  }
  if (!el0_diag_contexts_empty()) {
    console_puts("User-memory test refused: both contexts must be EMPTY; "
        "reset owned workloads explicitly.\n");
    return;
  }
  run_test();
}
