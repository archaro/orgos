#include "application_diag.h"
#include "application_image.h"
#include "console.h"
#include "el0_context_diag.h"
#include "el0_context_policy.h"
#include "el0_diag_support.h"
#include "el0_test.h"
#include "kernel_user_code.h"
#include "string.h"
#include "syscall.h"
#include "syscall_abi.h"
#include "user_memory.h"

// Bounded test oracles only, not another lifecycle or admission interface.
static struct {
  el0_context_info_t info;
  exception_frame_t frame;
  bool has_frame;
  unsigned char stack[EL0_APP_PAGE_SIZE], data[EL0_APP_PAGE_SIZE];
} before[EL0_CONTEXT_COUNT];
static uint64_t owned[EL0_CONTEXT_COUNT];
static unsigned int checks, failures;
static mmu_info_t initial_mmu;

static void check(bool ok, unsigned int id, const char *what) {
  checks++;
  if (!ok) {
    failures++;
    console_printf("Application admission FAIL: context %u, %s\n", id, what);
  }
}

static bool zero(const void *memory, size_t size) {
  const unsigned char *p = memory;
  for (size_t i = 0; i < size; i++)
    if (p[i])
      return false;
  return true;
}

static void snapshot(void) {
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    el0_context_get_info(id, &before[id].info);
    before[id].has_frame = el0_context_get_frame(id, &before[id].frame);
    memcpy(before[id].stack, el0_stack_backing(id), EL0_APP_PAGE_SIZE);
    memcpy(before[id].data, application_data_backing(id), EL0_APP_PAGE_SIZE);
  }
}

static void unchanged(unsigned int id) {
  el0_context_info_t info;
  exception_frame_t frame;
  check(el0_context_get_info(id, &info) &&
      el0_diag_same_context(&info, &before[id].info) &&
      el0_context_get_frame(id, &frame) == before[id].has_frame &&
      (!before[id].has_frame ||
       memcmp(&frame, &before[id].frame, sizeof(frame)) == 0) &&
      memcmp(el0_stack_backing(id), before[id].stack,
             EL0_APP_PAGE_SIZE) == 0 &&
      memcmp(application_data_backing(id), before[id].data,
             EL0_APP_PAGE_SIZE) == 0, id, "snapshot and both pages unchanged");
}

static void idle(void) {
  mmu_info_t now;
  mmu_get_info(&now);
  check(el0_diag_idle_ready() &&
        el0_diag_same_mappings(&now, &initial_mmu), 0,
        "idle root and permanent higher-half regime restored");
}

static bool remember(unsigned int id, bool started) {
  el0_context_info_t info;
  bool ok = started && el0_context_get_info(id, &info) && info.instance;
  check(ok, id, "admit test-owned instance");
  if (ok)
    owned[id] = info.instance;
  return ok;
}

static bool reset(unsigned int id) {
  el0_context_info_t info;
  bool ok = owned[id] && el0_context_get_info(id, &info) &&
      info.instance == owned[id] && el0_context_reset(id);
  check(ok, id, "reset only the test-owned instance");
  if (ok) {
    owned[id] = 0;
    el0_context_get_info(id, &info);
    check(info.state == EL0_CONTEXT_EMPTY && !info.instance &&
          info.workload == EL0_WORKLOAD_NONE && !info.physical_data &&
          !info.address_space_root, id, "reset clears workload association");
  }
  return ok;
}

static void initialised(unsigned int id) {
  el0_context_info_t info;
  exception_frame_t frame;
  const application_image_t *a = &application_image;
  exception_frame_t expected = {.elr = a->entry,
      .sp = a->stack.end, .sp_el0 = a->stack.end};
  check(el0_context_get_info(id, &info) && info.state == EL0_CONTEXT_READY &&
      info.workload == EL0_WORKLOAD_APPLICATION &&
      info.instance == owned[id] &&
      info.physical_stack == el0_stack_physical(id) &&
      info.physical_data == application_data_physical(id) &&
      info.address_space_root ==
          mmu_context_address_space(id)->root_physical &&
      el0_context_user_memory_ready(id), id, "READY identity/root/backing");
  check(el0_context_get_frame(id, &frame) &&
        memcmp(&frame, &expected, sizeof(frame)) == 0,
        id, "trusted entry, stack top and zero registers/NZCV/LR");
  const unsigned char *data = application_data_backing(id);
  size_t offset = (size_t)(a->data_start - a->writable.start);
  bool matches = true;
  for (size_t i = 0; i < EL0_APP_PAGE_SIZE; i++) {
    unsigned char expected_byte = i >= offset && i - offset < a->data_size ?
        a->data_template[i - offset] : 0;
    matches &= data[i] == expected_byte;
  }
  check(matches && zero(el0_stack_backing(id), EL0_APP_PAGE_SIZE), id,
        "exact template, zero BSS/unused writable capacity/stack");
}

static void legacy_policy(unsigned int id) {
  extern char el0_context_program_resume[], syscall_diag_exit_resume[];
  el0_context_info_t info;
  el0_context_get_info(id, &info);
  exception_frame_t frame = {.elr = (uintptr_t)el0_context_program_resume,
                            .esr = 0x56000040};
  check(el0_context_classify_svc(EL0_WORKLOAD_DIAGNOSTIC, &frame) ==
            EL0_CONTEXT_TRAP_YIELD &&
        el0_context_classify_svc(info.workload, &frame) ==
            EL0_CONTEXT_TRAP_FAULT, id, "synthetic legacy yield identity");
  frame.esr = 0x56000041;
  check(el0_context_classify_svc(EL0_WORKLOAD_DIAGNOSTIC, &frame) ==
            EL0_CONTEXT_TRAP_EXIT &&
        el0_context_classify_svc(info.workload, &frame) ==
            EL0_CONTEXT_TRAP_FAULT, id, "synthetic legacy exit identity gate");
  frame.elr = (uintptr_t)syscall_diag_exit_resume;
  check(el0_context_classify_svc(EL0_WORKLOAD_DIAGNOSTIC, &frame) ==
            EL0_CONTEXT_TRAP_EXIT &&
        el0_context_classify_svc(info.workload, &frame) ==
            EL0_CONTEXT_TRAP_FAULT, id, "synthetic exact-site identity gate");
}

static void completed(unsigned int id) {
  el0_context_info_t info;
  exception_frame_t frame;
  check(el0_context_get_info(id, &info) &&
      info.state == EL0_CONTEXT_YIELDED &&
      info.workload == EL0_WORKLOAD_APPLICATION &&
      info.instance == owned[id] &&
      info.resumptions == 1 && !info.yields && !info.result &&
      !info.kernel_failures && info.address_space_ok &&
      info.entered_root == info.address_space_root &&
      info.trapped_root == info.address_space_root &&
      info.restored_root == initial_mmu.ttbr0, id,
      "one application entry and syscall suspension, not legacy yield/exit");
  check(el0_context_get_frame(id, &frame) && frame.x[0] == SYSCALL_OK &&
      frame.x[1] == 0 && frame.x[8] == SYSCALL_NOP &&
      frame.elr >= application_image.text.start &&
      frame.elr < application_image.text.end &&
      (frame.spsr & 0x1fU) == 0 && frame.sp == frame.sp_el0 &&
      (frame.spsr & 0x3c0U) == info.expected_daif &&
      frame.sp == application_image.stack.end, id,
      "NOP status/result and post-SVC frame (BRK never resumed)");
  idle();
}

void application_admission_test(unsigned int id) {
  if (id >= EL0_CONTEXT_COUNT || !el0_diag_idle_ready() ||
      !el0_diag_contexts_empty()) {
    console_puts("Application admission test refused: require valid ID, "
                 "idle mappings and both contexts EMPTY.\n");
    return;
  }
  checks = failures = 0;
  memset(owned, 0, sizeof(owned));
  mmu_get_info(&initial_mmu);
  unsigned int peer = 1U - id;
  bool claimed = false;
  extern char __el0_text_start[];
  exception_frame_t diagnostic = {.elr = (uintptr_t)__el0_text_start,
      .sp = EL0_STACK_TOP, .sp_el0 = EL0_STACK_TOP};
  snapshot();
  check(!el0_context_start_application(EL0_CONTEXT_COUNT) &&
        !el0_context_start_application(UINT32_MAX), id, "invalid IDs reject");
  diagnostic.elr = application_image.entry;
  check(!el0_context_start(id, &diagnostic), id,
        "diagnostic API rejects application entry");
  diagnostic.elr = (uintptr_t)__el0_text_start;
  unchanged(id); unchanged(peer);
  paddr_t rejected_pa;
  const mmu_address_space_t *space = mmu_context_address_space(id);
  check(!kernel_user_instruction_valid(space, application_image.entry + 1,
                                      &rejected_pa) &&
        !kernel_user_instruction_valid(space, application_image.text.end,
                                      &rejected_pa) &&
        !kernel_user_instruction_valid(space, EL0_APP_TEXT_TOP - 4,
                                      &rejected_pa), id,
        "unaligned entry and application padding/capacity reject");
  // Both contexts are test-owned. Keep a READY peer around each entry.
  if (!remember(peer, el0_context_start_application(peer)))
    goto cleanup;
  initialised(peer);
  memset(application_data_backing(id), 0xa5, EL0_APP_PAGE_SIZE);
  memset(el0_stack_backing(id), 0x5a, EL0_APP_PAGE_SIZE);
  snapshot();
  if (!remember(id, el0_context_start_application(id)))
    goto cleanup;
  initialised(id);
  unchanged(peer);
  legacy_policy(id);
  snapshot();
  check(!el0_context_start_application(id) &&
        !el0_context_start(id, &diagnostic) &&
        !el0_context_diag_resume(id), id, "owned/diagnostic resume rejection");
  el0_test_result_t serial;
  check(!el0_test_run(&serial), id, "serial EL0 refuses owned context 0");
  unchanged(id); unchanged(peer);
  unsigned char byte;
  check(user_memory_validate(id, EL0_STACK_VA, 1, USER_MEMORY_WRITE) &&
      user_memory_copy_from(id, &byte, EL0_STACK_VA, 1) && byte == 0 &&
      !user_memory_validate(id, application_image.text.start, 1,
                            USER_MEMORY_READ) &&
      user_memory_validate(id, application_image.constants.start, 1,
                           USER_MEMORY_READ) &&
      !user_memory_validate(id, application_image.constants.start, 1,
                            USER_MEMORY_WRITE) &&
      user_memory_validate(id, EL0_APP_DATA_VA, 1, USER_MEMORY_WRITE), id,
      "application copy policy and executable rejection");
  if (!el0_context_resume(id)) {
    check(false, id, "raw production entry");
    goto cleanup;
  }
  el0_context_info_t info;
  el0_context_get_info(id, &info);
  check(info.state == EL0_CONTEXT_SYSCALL, id, "real svc #0 captured");
  // Make the peer genuinely available, so the following rejection proves
  // claim exclusion rather than merely retesting a busy slot.
  if (!reset(peer))
    goto cleanup;
  el0_syscall_request_t call;
  if (!(claimed = el0_context_syscall_begin(id, &call))) {
    check(false, id, "claim captured syscall");
    goto cleanup;
  }
  check(call.operation == SYSCALL_NOP &&
        zero(call.arguments, sizeof(call.arguments)), id, "captured NOP ABI");
  snapshot();
  check(!el0_context_start_application(id) &&
        !el0_context_start_application(peer) &&
        !el0_context_start(peer, &diagnostic) && !el0_context_reset(peer) &&
        !el0_context_resume(peer), id, "claim excludes slot mutation");
  unchanged(id); unchanged(peer);
  bool complete = el0_context_syscall_complete(id, SYSCALL_OK, 0);
  check(complete, id, "complete claimed call exactly once");
  claimed = !complete;
  if (!complete)
    goto cleanup;
  completed(id);
  if (!remember(peer, el0_context_start_application(peer)))
    goto cleanup;
  initialised(peer);
  if (!reset(id))
    goto cleanup;
  snapshot();
  if (!remember(id, el0_context_start_application(id)))
    goto cleanup;
  initialised(id);
  check(syscall_resume(id), id, "production NOP dispatch and completion");
  completed(id);
  unchanged(peer);
  // Explicitly reset after NOP; never enter its sentinel BRK.
  if (!reset(id))
    goto cleanup;
  if (!remember(id, el0_context_start(id, &diagnostic)))
    goto cleanup;
  check(zero(application_data_backing(id), EL0_APP_PAGE_SIZE) &&
        zero(el0_stack_backing(id), EL0_APP_PAGE_SIZE), id,
        "application-to-diagnostic reuse scrubs without template");
  if (!reset(id))
    goto cleanup;
  if (!remember(id, el0_context_diag_start(id, EL0_CONTEXT_DIAG_NORMAL)))
    goto cleanup;
  bool exited = true;
  for (unsigned int n = 0; n < EL0_CONTEXT_SLICES && exited; n++)
    exited = el0_context_diag_resume(id);
  el0_context_get_info(id, &info);
  check(exited && info.state == EL0_CONTEXT_EXITED, id,
        "diagnostic completes before direct application reuse");
  uint64_t previous_instance = info.instance;
  snapshot();
  diagnostic.elr = application_image.entry;
  check(!el0_context_start(id, &diagnostic), id,
        "rejected diagnostic admission retains EXITED evidence");
  unchanged(id); unchanged(peer);
  if (!remember(id, el0_context_start_application(id)))
    goto cleanup;
  initialised(id);
  el0_context_get_info(id, &info);
  check(info.instance == previous_instance + 1U, id,
        "rejection consumes no instance ID");
  memset(application_data_backing(id), 0xa5, EL0_APP_PAGE_SIZE);
  memset(el0_stack_backing(id), 0x5a, EL0_APP_PAGE_SIZE);
  if (!reset(id) || !remember(id, el0_context_start_application(id)))
    goto cleanup;
  initialised(id);
  if (!reset(id) ||
      !remember(id, el0_context_diag_start(id, EL0_CONTEXT_DIAG_FAULT)))
    goto cleanup;
  bool faulted = el0_context_diag_resume(id) && el0_context_diag_resume(id);
  el0_context_get_info(id, &info);
  check(faulted && info.state == EL0_CONTEXT_FAULTED, id,
        "existing diagnostic produces retained fault");
  snapshot();
  check(!el0_context_start_application(id), id,
        "FAULTED application admission rejects without reset");
  unchanged(id); unchanged(peer);
cleanup:
  if (claimed)
    check(el0_context_syscall_complete(id, SYSCALL_OK, 0), id,
          "release this test's service claim");
  for (unsigned int slot = 0; slot < EL0_CONTEXT_COUNT; slot++)
    if (owned[slot])
      reset(slot);
  idle();
  console_puts("Legacy SVC checks: synthetic classification; no executed "
               "cross-region branch. Transition guards: source-inspected.\n");
  console_printf("Application admission context %u: %s "
      "(%u checks, %u failures)\n", id, failures ? "FAIL" : "PASS",
      checks, failures);
}
