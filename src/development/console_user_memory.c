#include "execution_watchdog_diag.h"
#include "development.h"
#include "el0_diag_owner.h"
#include "process_limits.h"
#include "console_output.h"
#include "development_procedures.h"
#include "el0_context_diag.h"
#include "el0_diag_support.h"
#include "kernel_address.h"
#include "string.h"
#include "user_memory.h"
#include "application_image.h"
#include "syscall.h"
#include "syscall_abi.h"

extern char __el0_text_start[];

#define PAGE_BYTES ((size_t)EL0_STACK_BYTES)
#define DATA_BYTES ((size_t)EL0_APP_DATA_BYTES)
#define OBSERVED_BYTES ((size_t)EL0_APP_RODATA_BYTES)

_Static_assert(OBSERVED_BYTES >= DATA_BYTES && OBSERVED_BYTES >= PAGE_BYTES,
               "Diagnostic observation buffer covers each copied region");

// Fixed test storage, never the small foreground stack. Snapshots are test
// oracles only; the public memory mechanism owns no duplicate lifecycle.
static unsigned char expected[EL0_CONTEXT_COUNT][PAGE_BYTES];
static unsigned char expected_data[EL0_CONTEXT_COUNT][DATA_BYTES];
static unsigned char observed[OBSERVED_BYTES + 16U];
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
    const user_space_t *space=el0_context_slot_space(id);
    if (!space) {
      memset(expected[id],0,PAGE_BYTES); memset(expected_data[id],0,DATA_BYTES);
      continue;
    }
    memcpy(expected[id], space->stack.alias, PAGE_BYTES);
    memcpy(expected_data[id], el0_context_slot_space(id)->writable.alias,
        DATA_BYTES);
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
    const user_space_t *space=el0_context_slot_space(id);
    if (!space) {
      check(now.state == EL0_CONTEXT_EMPTY,"empty slot has no backing",id);
      continue;
    }
    // Known test-owned storage, also checks inaccessible lifecycle states.
    check(memcmp(expected[id], el0_context_slot_space(id)->stack.alias,
        PAGE_BYTES) == 0,
        "both backing pages preserved", id);
    check(memcmp(expected_data[id], el0_context_slot_space(id)->writable.alias,
        DATA_BYTES) == 0, "both private data extents preserved", id);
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
      {el0_context_slot_space(id)->stack.physical.start, 1,
          "own physical alias"},
      {el0_context_slot_space((id ? 0U : 1U))->stack.physical.start, 1,
          "peer physical alias"},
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
    const size_t offsets[] = {0, PAGE_BYTES - 1, 3, PAGE_BYTES - 13};
    const size_t lengths[] = {1, 1, 13, 13};
    for (unsigned int n = 0; n < 4; n++) {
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
    // The command starts only with both slots EMPTY and owns every
    // subsequent instance/claim in this synchronous diagnostic scope.
    if (el0_context_associated(diagnostic_reference(id)) &&
        el0_context_syscall_owned(id))
      check(el0_context_syscall_complete(id, SYSCALL_EINVAL, 0),
          "release test-owned claim", id);
    bool reset = diagnostic_retire(id);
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
    bool ok = el0_context_diag_create(id,development_application(), state ==
        EL0_CONTEXT_FAULTED ?
        EL0_CONTEXT_DIAG_FAULT : EL0_CONTEXT_DIAG_NORMAL,
            diagnostic_created(id));
    check(ok, "start owned context", id);
    if (!ok)
      return false;
    unsigned int slices = state == EL0_CONTEXT_YIELDED ? 1U :
        state == EL0_CONTEXT_EXITED ? EL0_CONTEXT_SLICES :
        state == EL0_CONTEXT_FAULTED ? 2U : 0U;
    for (unsigned int n = 0; n < slices; n++) {
      ok = el0_context_diag_resume(diagnostic_reference(id));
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
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    reject(id, EL0_STACK_VA, PAGE_BYTES, "inactive lifecycle");
    reject(id, EL0_APP_DATA_VA, 1, "inactive data");
    reject(id, development_application()->image.constants.start, 1, "inactive constants");
  }
}

static bool prepare_application(void) {
  if (!reset_all())
    return false;
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    bool ok = (el0_context_create_fatal_application(id,development_application(),
        diagnostic_created(id)) == PROCESS_OK);
    check(ok, "admit test-owned application", id);
    if (!ok)
      return false;
    ok = el0_context_launch(diagnostic_reference(id)) == PROCESS_OK;
    el0_context_info_t info;
    ok &= el0_context_get_info(id, &info) && info.state == EL0_CONTEXT_READY &&
        info.workload == EL0_WORKLOAD_APPLICATION;
    check(ok, "application state and identity", id);
    if (!ok)
      return false;
  }
  return true;
}

static void application_positive(void) {
  positive(); // Existing full-stack and guarded partial transfers.
  snapshot();
  const application_image_t *a = &development_application()->image;
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    for (size_t i = 0; i < DATA_BYTES; i++)
      expected_data[id][i] = (unsigned char)(0x27U + id * 71U + i * 13U);
    check(user_memory_copy_to(id, a->writable.start, expected_data[id],
        DATA_BYTES), "write complete private data/BSS/unused capacity", id);
    unchanged(); // Includes the peer before its different pattern is set.
    check(user_memory_copy_from(id, observed, a->writable.start, DATA_BYTES) &&
        memcmp(observed, expected_data[id], DATA_BYTES) == 0,
        "same VA resolves to distinct private data bytes", id);
    // Cross every internal page boundary as well as both region ends.
    for (unsigned int n = 0; n < 3U + EL0_APP_DATA_PAGES - 1U; n++) {
      size_t offset = n == 0 ? 0 : n == 1 ? DATA_BYTES - 1 :
          n == 2 ? DATA_BYTES - 13 : (n - 2U) * EL0_APP_PAGE_SIZE - 7U;
      size_t length = n < 2U ? 1U : 13U;
      memset(observed, 0xa7, sizeof(observed));
      check(user_memory_copy_from(id, observed + 7,
          a->writable.start + offset, length) &&
          memcmp(observed + 7, expected_data[id] + offset, length) == 0 &&
          filled(observed, 7, 0xa7) &&
          filled(observed + 7 + length, sizeof(observed) - 7 - length, 0xa7),
          "data ends and internal page-crossing read", id);
      memset(observed, 0xb3U + id, length);
      check(user_memory_copy_to(id, a->writable.start + offset, observed,
          length), "partial data write", id);
      memset(expected_data[id] + offset, 0xb3U + id, length);
      unchanged();
    }
    size_t size = (size_t)(a->constants.end - a->constants.start);
    if (!size) {
      reject(id, a->constants.start, DATA_BYTES, "empty constant backing");
      reject(id, a->constants.start, 1, "empty constants first byte");
      reject(id, a->constants.mapping_end - 1, 1,
             "empty constants last byte");
      continue;
    }
    const size_t constant_lengths[] = {size, 1, 1};
    const size_t constant_offsets[] = {0, 0, size - 1};
    for (unsigned int n = 0; n < 3; n++) {
      memset(observed, 0xa7, sizeof(observed));
      check(user_memory_copy_from(id, observed + 7,
          a->constants.start + constant_offsets[n], constant_lengths[n]) &&
          memcmp(observed + 7, a->constants.backing + constant_offsets[n],
                 constant_lengths[n]) == 0 && filled(observed, 7, 0xa7) &&
          filled(observed + 7 + constant_lengths[n],
                 sizeof(observed) - 7 - constant_lengths[n], 0xa7),
          "actual constants, first/last byte and exact-end read", id);
    }
    snapshot();
    memset(observed, 0xc7, sizeof(observed));
    check(!user_memory_validate(id, a->constants.start, size,
                               USER_MEMORY_WRITE) &&
          !user_memory_copy_to(id, a->constants.start, observed, size),
          "constant writes rejected", id);
    unchanged();
  }
}

static void application_negative(void) {
  const application_image_t *a = &development_application()->image;
  snapshot();
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    const struct { vaddr_t va; size_t size; const char *name; } cases[] = {
      {a->text.start, 1, "application text"},
      {a->text.end, 1, "application text padding"},
      {EL0_APP_TEXT_TOP - 4, 4, "unused executable capacity"},
      {(uintptr_t)__el0_text_start, 1, "diagnostic text"},
      {a->constants.end - 1, 2, "constants into padding"},
      {a->constants.end, 1, "entirely constant padding"},
      {a->constants.mapping_end - 1, 1, "last mapped padding byte"},
      {a->constants.start,
       (size_t)(a->writable.start - a->constants.start + 1),
       "cross-region constants to private data"},
      {a->writable.end - 1, 2, "data end crossing"},
      {a->writable.end, 1, "data exclusive end"},
      {a->writable.start - 1, 2, "below into private data"},
      {a->writable.start, DATA_BYTES + 1U, "private capacity overflow"},
      {EL0_STACK_TOP - 1, 2, "stack end crossing"},
      {EL0_STACK_VA - 1, 2, "guard into stack"},
      {EL0_STACK_GUARD_VA, 1, "stack guard"},
      {EL0_STACK_TOP, 1, "unmapped separation"},
      {(uintptr_t)a->data_template, 1, "privileged data template"},
      {el0_context_slot_space(id)->writable.physical.start, 1,
          "own data physical alias"},
      {el0_context_slot_space((id ? 0U : 1U))->writable.physical.start, 1,
          "peer data physical alias"},
      {el0_context_slot_space(id)->stack.physical.start, 1,
          "own stack physical alias"},
      {el0_context_slot_space((id ? 0U : 1U))->stack.physical.start, 1,
          "peer stack physical alias"},
      {(uintptr_t)el0_context_slot_space((id ? 0U : 1U))->writable.alias, 1,
          "peer high alias"},
      {KERNEL_BASE, 1, "privileged kernel VA"},
      {0x80000, 1, "privileged kernel PA"},
      {0xfe000000, 1, "Device PA"},
      {KERNEL_BASE + 0xfe000000, 1, "Device VA"},
      {0x600000000, 1, "PCIe Device"},
      {UINT64_MAX - 3, 8, "wrapping address"},
      {a->writable.start, 0, "zero length"}
    };
    for (unsigned int n = 0; n < sizeof(cases) / sizeof(cases[0]); n++) {
      if (!a->data_size && cases[n].va == (uintptr_t)a->data_template)
        continue; // Empty template marker denotes no backing to probe.
      if (cases[n].va == a->constants.mapping_end - 1 &&
          a->constants.end == a->constants.mapping_end)
        continue; // A full page has no last-byte immutable padding.
      reject(id, cases[n].va, cases[n].size, cases[n].name);
    }
    check(!user_memory_validate(id, a->writable.start, SIZE_MAX,
                               USER_MEMORY_READ) &&
          !user_memory_validate(id, a->constants.start, SIZE_MAX,
                               USER_MEMORY_READ), "huge length", id);
    check(!user_memory_validate(id, a->writable.start, 1,
        (user_memory_access_t)2), "invalid direction", id);
    unchanged();
    for (unsigned int page = 0; page < EL0_APP_DATA_PAGES; page++) {
      uint64_t offset = page * EL0_APP_PAGE_SIZE;
      reject(id, el0_context_slot_space(id)->writable.physical.start + offset,
          1,
             "own multi-page physical alias");
      reject(id, el0_context_slot_space((id ? 0U : 1U))->writable.physical.start +
          offset, 1,
             "peer multi-page physical alias");
      reject(id, (uintptr_t)el0_context_slot_space((id ? 0U : 1U))->writable.alias +
          offset, 1,
             "peer multi-page high alias");
    }
  }
  reject(EL0_CONTEXT_COUNT, a->writable.start, 1, "invalid application ID");
}

static void application_tests(void) {
  phase = "application READY";
  if (!prepare_application())
    return;
  const application_image_t *a = &development_application()->image;
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    if (a->data_size)
      check(user_memory_copy_from(id, observed, a->data_start, a->data_size) &&
          memcmp(observed, a->data_template, a->data_size) == 0,
          "read restored initialised data", id);
    size_t bss_size = (size_t)(a->bss.end - a->bss.start);
    if (bss_size)
      check(user_memory_copy_from(id, observed, a->bss.start, bss_size) &&
          filled(observed, bss_size, 0), "read zero-initialised BSS", id);
  }
  snapshot();
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    check(!(el0_context_create_fatal_application(id,development_application(),
        diagnostic_created(id)) == PROCESS_OK),
        "occupied application admission rejected transactionally", id);
    unchanged();
  }
  application_positive(); application_negative();
  // Reuse a single slot with the peer READY; compare all peer evidence.
  phase = "application reuse";
  if (!prepare_application())
    return;
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    memset(el0_context_slot_space(id)->writable.alias, 0x6b, DATA_BYTES);
    snapshot();
    check(diagnostic_retire(id) &&
        el0_context_diag_create(id,development_application(),
            EL0_CONTEXT_DIAG_NORMAL, diagnostic_created(id)),
        "application-to-diagnostic reuse", id);
    check(filled(el0_context_slot_space(id)->writable.alias, DATA_BYTES, 0),
        "diagnostic reuse scrubs application data", id);
    el0_context_get_info(id, &saved_info[id]);
    el0_context_get_frame(id, &saved_frame[id]);
    memcpy(expected[id], el0_context_slot_space(id)->stack.alias, PAGE_BYTES);
    memset(expected_data[id], 0, DATA_BYTES);
    unchanged(); // Refresh owner only; compare untouched peer snapshot.
    reject(id, a->constants.start, 1, "diagnostic loses constants authority");
    reject(id, a->writable.start, 1, "diagnostic loses data authority");
    memset(el0_context_slot_space(id)->writable.alias, 0x93, DATA_BYTES);
    check(diagnostic_retire(id) &&
        (el0_context_create_fatal_application(id,development_application(),
        diagnostic_created(id)) == PROCESS_OK),
        "application reuse restores copy authority", id);
    check(el0_context_launch(diagnostic_reference(id)) == PROCESS_OK,
        "explicit launch restores copy eligibility", id);
    el0_context_get_info(id, &saved_info[id]);
    el0_context_get_frame(id, &saved_frame[id]);
    memset(expected[id], 0, PAGE_BYTES);
    memset(expected_data[id], 0, DATA_BYTES);
    if (a->data_size)
      memcpy(expected_data[id] + (a->data_start - a->writable.start),
             a->data_template, a->data_size);
    check(user_memory_copy_from(id, observed, a->writable.start, DATA_BYTES) &&
        memcmp(observed, expected_data[id], DATA_BYTES) == 0,
        "application reuse restores template and zero unused capacity", id);
    unchanged();
  }
}

// A generic workload must never inherit a calculation diagnostic verdict,
// even when it starts at the same code address in the same slot.
static void diagnostic_identity(unsigned int id) {
  if (!reset_all())
    return;
  bool ok = el0_context_diag_create(id,development_application(),
      EL0_CONTEXT_DIAG_NORMAL, diagnostic_created(id));
  for (unsigned int n = 0; ok && n < EL0_CONTEXT_SLICES; n++)
    ok = el0_context_diag_resume(diagnostic_reference(id));
  el0_context_diag_info_t diagnostic;
  ok = el0_context_diag_get_info(id, &diagnostic) && ok &&
      diagnostic.applicable && diagnostic.passed;
  check(ok, "calculation verdict belongs to completed instance", id);
  if (!ok)
    return;
  uint64_t original = diagnostic.execution.instance;
  exception_frame_t initial = {.elr = (uintptr_t)__el0_text_start,
    .sp = EL0_STACK_TOP, .sp_el0 = EL0_STACK_TOP, .spsr = 0xa0000000ULL};
  ok = diagnostic_retire(id) &&
      (el0_context_create_diagnostic(id,development_application(), &initial,
      diagnostic_created(id)) == PROCESS_OK);
  check(ok, "destroy completed owner before fresh creation", id);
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
  check(!el0_context_diag_resume(diagnostic_reference(id)),
      "diagnostic resume refuses generic workload", id);
  check(!(el0_context_create_diagnostic(id,development_application(), &initial,
      diagnostic_created(id)) == PROCESS_OK), "live start refused", id);
  el0_context_get_info(id, &after);
  check(el0_diag_same_context(&before, &after),
      "refused diagnostic resume/start preserve instance and state", id);
  ok = diagnostic_retire(id);
  check(ok && el0_context_diag_get_info(id, &diagnostic) &&
      diagnostic.execution.state == EL0_CONTEXT_EMPTY &&
      !diagnostic.execution.instance && !diagnostic.applicable,
      "mechanism reset invalidates diagnostic association", id);
  if (!ok)
    return;
  ok = el0_context_diag_create(id,development_application(),
      EL0_CONTEXT_DIAG_FAULT, diagnostic_created(id));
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
  if (!el0_context_diag_create(0,development_application(),
      EL0_CONTEXT_DIAG_NORMAL, diagnostic_created(0))) {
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
  application_tests();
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
  console_printf("User-memory "
      "test: %s (%u checks, %u failures)\n",
      failures ? "FAIL" : "PASS", checks, failures);
}

void development_usermem(void) {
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
