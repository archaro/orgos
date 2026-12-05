#include "application_diag.h"
#include "application_diagnostics.h"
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
          !info.address_space_root &&
          info.completion_reason == EL0_COMPLETION_NONE && !info.exit_status,
          id, "reset clears workload and completion association");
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
      info.completion_reason == EL0_COMPLETION_NONE && !info.exit_status &&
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

#if APPLICATION_ACCEPTANCE_DIAGNOSTICS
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

#endif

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
  el0_context_info_t info;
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
        (application_image.text.end == EL0_APP_TEXT_TOP ||
         !kernel_user_instruction_valid(space, EL0_APP_TEXT_TOP - 4,
                                        &rejected_pa)), id,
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
      (user_memory_validate(id, application_image.constants.start, 1,
                            USER_MEMORY_READ) ==
       (application_image.constants.end >
        application_image.constants.start)) &&
      !user_memory_validate(id, application_image.constants.start, 1,
                            USER_MEMORY_WRITE) &&
      user_memory_validate(id, EL0_APP_DATA_VA, 1, USER_MEMORY_WRITE), id,
      "application copy policy and executable rejection");
#if APPLICATION_ACCEPTANCE_DIAGNOSTICS
  if (!el0_context_resume(id)) {
    check(false, id, "raw production entry");
    goto cleanup;
  }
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
#endif
  // Reset the inspected application; acceptance stopped after its NOP.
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
#if !APPLICATION_ACCEPTANCE_DIAGNOSTICS
  console_puts("Acceptance admission execution: UNAVAILABLE (no contract).\n");
#endif
  console_printf("Application admission "
#if !APPLICATION_ACCEPTANCE_DIAGNOSTICS
      "generic "
#endif
      "context %u: %s "
      "(%u checks, %u failures)\n", id, failures ? "FAIL" : "PASS",
      checks, failures);
}

#if APPLICATION_ACCEPTANCE_DIAGNOSTICS || APPLICATION_STARTUP_DIAGNOSTICS
#include "usb.h"
#include "console_midi.h"

static void execution_snapshot(unsigned int id) {
  snapshot();
  // Reuse the active slot's two snapshot pages for immutable-byte oracles.
  // The peer retains full private data/stack/frame/lifecycle snapshots.
  memcpy(before[id].stack, application_image.text.backing, EL0_APP_PAGE_SIZE);
  memcpy(before[id].data, application_image.constants.backing,
         EL0_APP_PAGE_SIZE);
}

static void execution_environment(void) {
  mmu_info_t now;
  mmu_get_info(&now);
  if (!el0_diag_idle_ready() ||
      !el0_diag_same_mappings(&now, &initial_mmu))
    exception_panic(4, 0, (uintptr_t)execution_environment, 0, 5);
  idle();
}

static void execution_preserved(unsigned int id) {
  unchanged(1U - id);
  check(memcmp(before[id].stack, application_image.text.backing,
               EL0_APP_PAGE_SIZE) == 0 &&
        memcmp(before[id].data, application_image.constants.backing,
               EL0_APP_PAGE_SIZE) == 0, id, "immutable pages unchanged");
  execution_environment();
}

#endif

#if APPLICATION_ACCEPTANCE_DIAGNOSTICS
// Execution acceptance shares this command family's fixed snapshots and
// ownership bookkeeping; it adds no backing or translation-table storage.
#include "application.acceptance.h"
#include "../userspace/applications/acceptance/acceptance.h"
#include "ipc_abi.h"

_Static_assert(APP_ACCEPTANCE_CONTROL_SIZE == sizeof(struct acceptance_control),
               "Acceptance control layout");
_Static_assert(APP_ORGOS_SYSCALL_RESUME_SIZE == 4 &&
               APP_ACCEPTANCE_WRAPPER_BUFFER_SIZE == 32,
               "Reusable-wrapper diagnostic sites and buffer");
_Static_assert(APP_ACCEPTANCE_CONSTANTS_SIZE == 16 &&
               APP_ACCEPTANCE_INITIALISED_SIZE == 8 &&
               APP_ACCEPTANCE_ZERO_SIZE == 8, "Acceptance object sizes");

static bool execution_start(unsigned int id, unsigned long mode,
    vaddr_t target) {
  execution_snapshot(id);
  bool ok = remember(id, el0_context_start_application(id));
  execution_preserved(id);
  if (!ok)
    return false;
  initialised(id);
  el0_context_info_t info;
  check(el0_context_get_info(id, &info) && !info.resumptions && !info.yields &&
        !info.result && !info.kernel_failures && !info.entered_root &&
        !info.trapped_root && !info.restored_root, id,
        "fresh execution counters and observations");
  struct acceptance_control control = {.mode = mode, .target = target,
      .private_end = application_image.writable.end};
  execution_snapshot(id);
  ok = user_memory_copy_to(id, APP_ACCEPTANCE_CONTROL, &control, sizeof(control));
  check(ok, id, "private diagnostic mode, no entry/register ABI change");
  execution_preserved(id);
  return ok;
}

static bool execution_reset(unsigned int id) {
  execution_snapshot(id);
  bool ok = reset(id);
  execution_preserved(id);
  return ok;
}

static bool record(unsigned int id, struct acceptance_control *control) {
  bool ok = user_memory_copy_from(id, control, APP_ACCEPTANCE_CONTROL,
                                 sizeof(*control));
  check(ok, id, "observe application results through controlled copies");
  return ok;
}

static bool private_matches(unsigned int id, const unsigned char *expected) {
  unsigned char chunk[64];
  for (size_t offset = 0; offset < EL0_APP_PAGE_SIZE; offset += sizeof(chunk))
    if (!user_memory_copy_from(id, chunk,
          application_image.writable.start + offset, sizeof(chunk)) ||
        memcmp(chunk, expected + offset, sizeof(chunk)))
      return false;
  return true;
}

// One page on the kernel stack, only during foreground service; all peer
// and immutable snapshots are static. No EL0 transition frame is live here.
__attribute__((noinline)) static bool execution_service(unsigned int id, unsigned long phase,
    const exception_frame_t *pending) {
  unsigned char data[EL0_APP_PAGE_SIZE];
  bool rejected = phase >= 5 && phase <= 9;
  if (rejected && !user_memory_copy_from(id, data,
        application_image.writable.start, sizeof(data))) {
    check(false, id, "snapshot rejected IPC destination");
    return false;
  }
  execution_snapshot(id);
  bool ok = syscall_service(id); // Actual captured registers, production IPC.
  execution_preserved(id);
  exception_frame_t after;
  el0_context_info_t info;
  bool observed = el0_context_get_frame(id, &after) &&
      el0_context_get_info(id, &info);
  int64_t status = rejected ? SYSCALL_EFAULT : SYSCALL_OK;
  uint64_t length = phase >= 2 && phase <= 4 ? 16 : 0;
  check(ok && observed && info.state == EL0_CONTEXT_YIELDED &&
        !el0_context_syscall_owned(id) && after.x[0] == (uint64_t)status &&
        after.x[1] == length, id, "production syscall status/result/completion");
  if (observed) {
    after.x[0] = pending->x[0]; after.x[1] = pending->x[1];
    check(memcmp(&after, pending, sizeof(after)) == 0, id,
          "completion changes only x0/x1, not PC/SP/PSTATE/preserved registers");
  }
  if (rejected)
    check(private_matches(id, data), id,
          "rejected IPC preserves complete caller data/unused capacity");
  return ok && observed;
}

static bool execution_step(unsigned int id, unsigned long phase) {
  execution_snapshot(id);
  bool ok = el0_context_resume(id);
  execution_preserved(id);
  el0_context_info_t info;
  exception_frame_t pending;
  struct acceptance_control c;
  bool observed = el0_context_get_info(id, &info) &&
      el0_context_get_frame(id, &pending) && record(id, &c);
  check(ok && observed, id, "bounded real EL0 entry and result observation");
  if (!ok || !observed)
    return false;
  unsigned long initial = 0, zero_value = 0;
  bool globals = user_memory_copy_from(id, &initial,
      APP_ACCEPTANCE_INITIALISED, sizeof(initial)) &&
      user_memory_copy_from(id, &zero_value, APP_ACCEPTANCE_ZERO,
                            sizeof(zero_value));
  uint64_t verified = phase == 1 ? 0 :
      256U | ((1U << (phase - 2U)) - 1U);
  check(c.phase == phase && !c.failures && c.verified == verified &&
        c.initial == 5 && !c.zero && c.result == 47 && globals &&
        initial == (phase == 1 ? 6U : 7U) &&
        zero_value == (phase == 1 ? 47U : 48U), id,
        "C calculation, initial globals, persistent state and consumed replies");
  check(info.state == EL0_CONTEXT_SYSCALL &&
        info.workload == EL0_WORKLOAD_APPLICATION && info.instance == owned[id] &&
        info.resumptions == phase && !info.yields && !info.result &&
        !info.kernel_failures && info.address_space_ok &&
        info.entered_root == info.address_space_root &&
        info.trapped_root == info.address_space_root &&
        info.restored_root == initial_mmu.ttbr0 &&
        pending.vector == 8 && pending.esr == 0x56000000 &&
        (pending.spsr & 0x1fU) == 0 &&
        (pending.spsr & 0x3c0U) == info.expected_daif &&
        pending.sp == pending.sp_el0 && !(pending.sp & 15U) &&
        pending.sp >= EL0_STACK_VA && pending.sp < EL0_STACK_TOP &&
        c.stack >= pending.sp && c.stack + 32 <= EL0_STACK_TOP &&
        pending.elr == (phase == ACCEPTANCE_COMPLETE ?
            APP_ACCEPTANCE_COMPLETE : APP_ACCEPTANCE_CALL_RESUME), id,
        "owned trap, exact linked continuation, live aligned private stack");
  if (c.phase != phase || c.failures || c.verified != verified)
    console_printf("  context %u phase expected=%lu observed=%lu "
        "application failures=%lu verified=0x%lx expected=0x%llx\n", id,
        phase, c.phase, c.failures, c.verified, (unsigned long long)verified);
  uint64_t operation = phase == 1 || phase == ACCEPTANCE_COMPLETE ?
      SYSCALL_NOP : SYSCALL_IPC_CALL;
  check(pending.x[8] == operation, id, "application-originated syscall operation");
  if (operation == SYSCALL_NOP) {
    bool canonical = true;
    for (unsigned int n = 0; n < 6; n++)
      canonical &= pending.x[n] == 0;
    check(canonical, id, "application supplied canonical NOP arguments");
  } else {
    vaddr_t buffer = APP_ACCEPTANCE_CONTROL +
        offsetof(struct acceptance_control, buffer);
    vaddr_t request = APP_ACCEPTANCE_CONSTANTS, reply = buffer;
    size_t length = 16, capacity = 16;
    if (phase == 3) { request = buffer; reply = c.stack; }
    if (phase == 4) { request = buffer; reply = buffer + 4; }
    if (phase == 5) reply = APP_ACCEPTANCE_CONSTANTS;
    if (phase == 6) reply = APP_ACCEPTANCE_ENTRY;
    if (phase == 7) request = APP_ACCEPTANCE_ENTRY;
    if (phase == 8) {
      request = application_image.constants.end - 1; length = capacity = 2;
    }
    if (phase == 9) {
      reply = application_image.writable.end - 1; length = 1; capacity = 2;
    }
    check(pending.x[0] == IPC_ENDPOINT_ECHO && pending.x[1] == IPC_ECHO &&
          pending.x[2] == request && pending.x[3] == length &&
          pending.x[4] == reply && pending.x[5] == capacity, id,
          "actual EL0 IPC arguments match linked buffers and expected extents");
  }
  if (info.state != EL0_CONTEXT_SYSCALL)
    return false;
  bool serviced = execution_service(id, phase, &pending);
  // Service has returned: its one-page automatic oracle is no longer live.
  // Use main's bounded foreground pattern between application slices.
  usb_service();
  console_midi_service();
  execution_environment();
  return serviced;
}

static void execution_phase(const char *name, unsigned int previous) {
  console_printf("Application execution %s: %s\n", name,
                 failures == previous ? "PASS" : "FAIL");
}

static bool execution_fault(unsigned int id, unsigned long mode) {
  extern char el0_context_program_resume[];
  vaddr_t target = mode == ACCEPTANCE_STORE_TEXT ? APP_ACCEPTANCE_ENTRY :
      mode == ACCEPTANCE_STORE_CONSTANT || mode == ACCEPTANCE_EXECUTE_CONSTANT ?
          APP_ACCEPTANCE_CONSTANTS :
      mode == ACCEPTANCE_GUARD ? EL0_STACK_GUARD_VA :
      mode == ACCEPTANCE_EXECUTE_DATA ? application_image.writable.start :
      mode == ACCEPTANCE_PEER_ALIAS ? application_data_physical(1U - id) :
          (uintptr_t)el0_context_program_resume - 4;
  if (!execution_start(1U - id, ACCEPTANCE_EXECUTE, 0) ||
      !execution_step(1U - id, 1) || !execution_start(id, mode, target))
    return false;
  uint64_t instance = owned[id];
  execution_snapshot(id);
  bool ok = el0_context_resume(id);
  execution_preserved(id);
  el0_context_fault_t fault;
  el0_context_info_t info;
  bool got = el0_context_get_fault(id, &fault) &&
      el0_context_get_info(id, &info);
  bool fetch = mode == ACCEPTANCE_EXECUTE_DATA ||
      mode == ACCEPTANCE_EXECUTE_CONSTANT;
  bool store = mode == ACCEPTANCE_STORE_TEXT || mode == ACCEPTANCE_STORE_CONSTANT;
  vaddr_t pc = fetch ? target : store ? APP_ACCEPTANCE_STORE :
      mode == ACCEPTANCE_LEGACY ? target + 4 : APP_ACCEPTANCE_LOAD;
  check(ok && got && info.state == EL0_CONTEXT_FAULTED &&
        info.workload == EL0_WORKLOAD_APPLICATION && info.instance == instance &&
        info.resumptions == 1 && !info.yields && !info.result &&
        info.address_space_ok && !info.kernel_failures &&
        info.entered_root == info.address_space_root &&
        info.trapped_root == info.address_space_root &&
        info.restored_root == initial_mmu.ttbr0 &&
        fault.context_id == id && fault.frame.vector == 8 &&
        !(fault.frame.spsr & 0x1fU) &&
        (fault.frame.spsr & 0x3c0U) == info.expected_daif &&
        fault.frame.sp == fault.frame.sp_el0 && !(fault.frame.sp & 15U) &&
        fault.frame.sp >= EL0_STACK_VA && fault.frame.sp < EL0_STACK_TOP &&
        fault.frame.elr == pc, id,
        "contained owned fault, exact instruction/fetch PC and restored environment");
  if (got)
    console_printf("  context %u mode %lu: PC=0x%llx expected=0x%llx "
        "ESR=0x%llx FAR=0x%llx target=0x%llx\n", id, mode,
        (unsigned long long)fault.frame.elr, (unsigned long long)pc,
        (unsigned long long)fault.frame.esr, (unsigned long long)fault.frame.far,
        (unsigned long long)target);
  if (got && mode == ACCEPTANCE_LEGACY) {
    check(fault.frame.esr == 0x56000040 && !fault.far_valid &&
          el0_context_classify_svc(EL0_WORKLOAD_DIAGNOSTIC, &fault.frame) ==
              EL0_CONTEXT_TRAP_YIELD &&
          el0_context_classify_svc(info.workload, &fault.frame) ==
              EL0_CONTEXT_TRAP_FAULT, id,
          "executed valid diagnostic SVC rejected by application identity");
  } else if (got) {
    unsigned int fsc = mode == ACCEPTANCE_GUARD ? 5U :
        mode == ACCEPTANCE_PEER_ALIAS ? kernel_user_alias_fault(target) : 15U;
    check(fsc && (fault.frame.esr >> 26) == (fetch ? 0x20U : 0x24U) &&
          (fault.frame.esr & (1U << 25)) &&
          (fault.frame.esr & 0x3fU) == fsc &&
          (fetch || ((fault.frame.esr >> 6) & 1U) == store) &&
          fault.far_valid && fault.frame.far == target, id,
          "expected lower-EL abort category/level/WnR and valid FAR");
  }
  // The active negative never resumes. Its peer consumes NOP and reaches
  // a real IPC trap after the fault, proving continued independent progress.
  if (!execution_step(1U - id, 2) || !execution_reset(id) ||
      !execution_start(id, ACCEPTANCE_EXECUTE, 0))
    return false;
  check(owned[id] > instance, id, "fresh restart identity after retained fault");
  return execution_reset(id) && execution_reset(1U - id) && ok && got;
}

void application_execution_test(void) {
  if (!el0_diag_idle_ready() || !el0_diag_contexts_empty()) {
    console_puts("Application execution test refused: require idle mappings "
                 "and both contexts EMPTY.\n");
    return;
  }
  checks = failures = 0;
  memset(owned, 0, sizeof(owned));
  mmu_get_info(&initial_mmu);
  unsigned int previous = failures;
  if (!application_image_valid() ||
      application_image.text.mapping_end - application_image.text.start !=
          EL0_APP_PAGE_SIZE ||
      application_image.constants.mapping_end - application_image.constants.start !=
          EL0_APP_PAGE_SIZE) {
    check(false, 0, "bounded immutable snapshot capacities");
    goto cleanup;
  }
  previous = failures;
  if (!execution_start(0, ACCEPTANCE_EXECUTE, 0) ||
      !execution_start(1, ACCEPTANCE_EXECUTE, 0))
    goto cleanup;
  check(owned[0] && owned[1] && owned[0] != owned[1] &&
        application_data_physical(0) != application_data_physical(1) &&
        el0_stack_physical(0) != el0_stack_physical(1), 0,
        "unique instances, shared immutable VAs, distinct private backing");
  if (!execution_step(0, 1) || !execution_step(0, 2) || !execution_step(1, 1))
    goto cleanup;
  execution_phase("independent C calculation", previous);
  execution_phase("persistent application state", previous);
  execution_phase("asymmetric instances and isolation", previous);
  previous = failures;
  // Deliberately unequal histories, then alternate bounded production steps.
  for (unsigned int phase = 2; phase <= ACCEPTANCE_COMPLETE; phase++) {
    if ((phase >= 3 && !execution_step(0, phase)) || !execution_step(1, phase))
      goto cleanup;
  }
  execution_phase("genuine application IPC", previous);
  execution_phase("application-side reply consumption", previous);
  execution_phase("rejected application IPC buffers", previous);
  previous = failures;
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    uint64_t old = owned[id];
    if (!execution_reset(id) || !execution_start(id, ACCEPTANCE_EXECUTE, 0))
      goto cleanup;
    check(owned[id] > old, id, "fresh restart after successful completion");
  }
  if (!execution_reset(0) || !execution_reset(1))
    goto cleanup;
  execution_phase("successful reset/restart/template restoration", previous);
  const char *names[] = {"text store", "constant store", "stack guard",
      "private data XN", "constant XN", "peer data alias", "workload policy"};
  for (unsigned int mode = ACCEPTANCE_STORE_TEXT; mode <= ACCEPTANCE_LEGACY;
       mode++) {
    previous = failures;
    for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++)
      if (!execution_fault(id, mode)) {
        check(false, id, "mandatory fault/restart phase incomplete");
        goto cleanup;
      }
    execution_phase(names[mode - ACCEPTANCE_STORE_TEXT], previous);
  }
cleanup:
  previous = failures;
  // Release any test-owned claim before resetting either peer.
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    el0_context_info_t info;
    if (owned[id] && el0_context_get_info(id, &info) &&
        info.instance == owned[id] && el0_context_syscall_owned(id))
      check(el0_context_syscall_complete(id, SYSCALL_EINVAL, 0), id,
            "release only test-owned claim");
  }
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    if (owned[id]) {
      execution_reset(id);
    }
  }
  execution_environment();
  check(el0_diag_contexts_empty(), 0, "final EMPTY slots and released ownership");
  execution_phase("final environment restoration", previous);
  console_printf("Application execution test: %s (%u checks, %u failures)\n",
                 failures ? "FAIL" : "PASS", checks, failures);
}

// Reuse admission's snapshots and ownership; no additional page buffers.
static bool termination_step(unsigned int id, int32_t status, bool rejected) {
  snapshot();
  bool entered = el0_context_resume(id);
  unchanged(1U - id);
  exception_frame_t pending, after;
  el0_context_info_t info;
  struct acceptance_control c;
  bool observed = el0_context_get_frame(id, &pending) && record(id, &c);
  check(entered && observed && pending.x[8] == SYSCALL_EXIT &&
        pending.elr == APP_ACCEPTANCE_CALL_RESUME &&
        pending.x[0] == (rejected ? UINT64_C(0xffffffff) :
            (uint64_t)(int64_t)status) && !pending.x[1] && !pending.x[2] &&
        !pending.x[3] && !pending.x[4] && !pending.x[5] &&
        c.phase == (rejected ? 1U : 2U) && !c.failures, id,
        "actual application EXIT registers, continuation and phase");
  if (!entered || !observed)
    return false;
  snapshot();
  bool serviced = syscall_service(id);
  unchanged(1U - id);
  bool valid = el0_context_get_info(id, &info) &&
      el0_context_get_frame(id, &after);
  check(serviced && valid && !el0_context_syscall_owned(id) &&
        info.state == (rejected ? EL0_CONTEXT_YIELDED : EL0_CONTEXT_EXITED) &&
        info.completion_reason == (rejected ? EL0_COMPLETION_NONE :
            EL0_COMPLETION_APPLICATION_EXIT) &&
        info.exit_status == (rejected ? 0 : status) &&
        info.instance == owned[id] && !info.yields && !info.result &&
        !info.kernel_failures && info.address_space_ok, id,
        "completion state, signed status, unchanged counters and claim release");
  if (rejected) {
    check(after.x[0] == (uint64_t)(int64_t)SYSCALL_EINVAL && !after.x[1],
        id, "recoverable EXIT error and zero result");
    after.x[0] = pending.x[0]; after.x[1] = pending.x[1];
  }
  check(valid && memcmp(&after, &pending, sizeof(after)) == 0, id,
        "captured frame preserved (returning rejection changes only x0/x1)");
  // Trusted diagnostic oracle: controlled copies deliberately reject EXITED.
  memcpy(&c, (const unsigned char *)application_data_backing(id) +
      (APP_ACCEPTANCE_CONTROL - EL0_APP_DATA_VA), sizeof(c));
  check(c.phase == (rejected ? 1U : 2U) && !c.failures &&
        (rejected || c.mode != ACCEPTANCE_EXIT_REJECT || c.verified == 1),
        id, "no unexpected return; application consumed prior rejection");
  if (!rejected) {
    snapshot();
    check(!syscall_resume(id) && !el0_context_resume(id) &&
          !syscall_service(id) && !el0_context_syscall_exit(id, 0) &&
          !el0_context_syscall_complete(id, 0, 0) &&
          !el0_context_owns_stack(id) &&
          !user_memory_validate(id, EL0_STACK_VA, 1, USER_MEMORY_READ) &&
          !user_memory_copy_from(id, &c, EL0_APP_DATA_VA, sizeof(c)) &&
          !user_memory_copy_to(id, EL0_APP_DATA_VA, &c, sizeof(c)), id,
          "EXITED rejects resume, duplicate completions and controlled copies");
    unchanged(id); unchanged(1U - id);
    console_printf("  Application termination context %u status %d: %s\n",
        id, (int)status, serviced && valid ? "EXITED" : "FAIL");
  }
  usb_service();
  console_midi_service();
  execution_environment();
  return serviced && valid;
}

void application_termination_test(void) {
  if (!el0_diag_idle_ready() || !el0_diag_contexts_empty()) {
    console_puts("Application termination test refused: require idle mappings "
                 "and both contexts EMPTY.\n");
    return;
  }
  checks = failures = 0;
  memset(owned, 0, sizeof(owned));
  mmu_get_info(&initial_mmu);
  const int32_t statuses[] = {0, 1, -1, INT32_MAX, INT32_MIN};
  for (unsigned int n = 0; n < sizeof(statuses) / sizeof(statuses[0]); n++) {
    // Both are admitted before stepping; one has an extra rejected call.
    if (!execution_start(0, ACCEPTANCE_EXIT_REJECT,
            (uint64_t)(int64_t)statuses[n]) ||
        !execution_start(1, ACCEPTANCE_EXIT,
            (uint64_t)(int64_t)statuses[n]) ||
        !termination_step(0, statuses[n], true) ||
        !termination_step(1, statuses[n], false) ||
        !termination_step(0, statuses[n], false))
      goto cleanup;
    // Rejected diagnostic admission must retain EXITED evidence.
    exception_frame_t invalid = {.elr = application_image.entry,
        .sp = EL0_STACK_TOP, .sp_el0 = EL0_STACK_TOP};
    snapshot();
    check(!el0_context_start(0, &invalid), 0,
          "rejected start preserves exited evidence");
    unchanged(0); unchanged(1);
    // Serial EL0 may overwrite both released pages, but not saved records.
    el0_test_result_t serial;
    snapshot();
    bool ran = el0_test_run(&serial);
    el0_context_info_t info;
    exception_frame_t frame;
    check(ran && el0_context_get_info(0, &info) &&
          el0_diag_same_context(&info, &before[0].info) &&
          el0_context_get_frame(0, &frame) &&
          memcmp(&frame, &before[0].frame, sizeof(frame)) == 0 &&
          !user_memory_validate(0, EL0_APP_DATA_VA, 1, USER_MEMORY_READ), 0,
          "serial backing reuse retains signed exit and full frame");
    unchanged(1);
    for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
      uint64_t old = owned[id];
      snapshot();
      bool started = remember(id, el0_context_start_application(id));
      unchanged(1U - id);
      if (!started)
        goto cleanup;
      initialised(id);
      check(owned[id] > old, id, "direct EXITED restart has fresh identity");
      if (!reset(id))
        goto cleanup;
    }
  }
  // Diagnostic callers really execute EXIT, with malformed arguments too:
  // the admission error must precede argument checks, then remain resumable.
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    extern char ipc_diag_trap[];
    exception_frame_t initial = {.elr = (uintptr_t)ipc_diag_trap,
        .sp = EL0_STACK_TOP, .sp_el0 = EL0_STACK_TOP};
    initial.x[8] = SYSCALL_EXIT;
    initial.x[0] = UINT64_C(0xffffffff);
    initial.x[1] = 1;
    if (!remember(id, el0_context_start(id, &initial)))
      goto cleanup;
    snapshot();
    bool resumed = syscall_resume(id);
    unchanged(1U - id);
    exception_frame_t frame;
    el0_context_info_t info;
    check(resumed && el0_context_get_info(id, &info) &&
          info.state == EL0_CONTEXT_YIELDED &&
          info.completion_reason == EL0_COMPLETION_NONE &&
          el0_context_get_frame(id, &frame) &&
          frame.x[0] == (uint64_t)(int64_t)SYSCALL_EACCES && !frame.x[1] &&
          !el0_context_syscall_owned(id), id,
          "actual diagnostic EXIT rejects before invalid arguments");
    snapshot();
    bool faulted = el0_context_resume(id); // Following diagnostic BRK.
    unchanged(1U - id);
    check(faulted && el0_context_get_info(id, &info) &&
          info.state == EL0_CONTEXT_FAULTED &&
          info.completion_reason == EL0_COMPLETION_NONE && !info.exit_status,
          id, "owned fault is not normal application completion");
    snapshot();
    check(!el0_context_start_application(id) && !el0_context_resume(id), id,
          "FAULTED still requires explicit reset");
    unchanged(id); unchanged(1U - id);
    if (!reset(id))
      goto cleanup;
    if (!remember(id, el0_context_diag_start(id, EL0_CONTEXT_DIAG_NORMAL)))
      goto cleanup;
    bool legacy = true;
    for (unsigned int n = 0; n < EL0_CONTEXT_SLICES && legacy; n++)
      legacy = el0_context_diag_resume(id);
    check(legacy && el0_context_get_info(id, &info) &&
          info.state == EL0_CONTEXT_EXITED && info.result == 42 &&
          info.completion_reason == EL0_COMPLETION_LEGACY_DIAGNOSTIC, id,
          "legacy diagnostic exit remains distinct");
    if (!reset(id))
      goto cleanup;
  }
cleanup:
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    el0_context_info_t info;
    if (owned[id] && el0_context_get_info(id, &info) &&
        info.instance == owned[id]) {
      if (el0_context_syscall_owned(id))
        check(el0_context_syscall_complete(id, SYSCALL_EINVAL, 0), id,
              "release only this test's claim");
      reset(id);
    }
  }
  execution_environment();
  check(el0_diag_contexts_empty(), 0, "final EMPTY slots");
  console_printf("Application termination test: %s (%u checks, %u failures)\n",
      failures ? "FAIL" : "PASS", checks, failures);
}

// Reusable-wrapper acceptance reuses the established snapshots and claims.
static bool runtime_buffers(unsigned int id, const struct acceptance_control *c,
    unsigned int phase) {
  struct acceptance_wrapper_buffer buffer;
  const unsigned char *expected = application_image.constants.backing +
      (APP_ACCEPTANCE_CONSTANTS - application_image.constants.start);
  bool ok = user_memory_copy_from(id, &buffer, APP_ACCEPTANCE_WRAPPER_BUFFER,
                                 sizeof(buffer));
  for (unsigned int i = 0; ok && i < 8; i++)
    ok = buffer.left[i] == 0xa5 && buffer.right[i] == 0xa5;
  for (unsigned int i = 0; ok && i < 16; i++)
    ok = buffer.data[i] == (phase >= 3 ? expected[i] : 0xa5);
  check(ok, id, "ordinary private reply bytes and both guards");
  bool stack = user_memory_copy_from(id, &buffer, c->stack, sizeof(buffer));
  for (unsigned int i = 0; stack && i < 8; i++)
    stack = buffer.left[i] == 0x5a && buffer.right[i] == 0x5a;
  for (unsigned int i = 0; stack && i < 16; i++)
    stack = buffer.data[i] == (phase >= 4 ? expected[i] : 0x5a);
  check(stack, id, "live ordinary stack reply bytes and both guards");
  return ok && stack;
}

static bool runtime_step(unsigned int id, unsigned int phase) {
  execution_snapshot(id);
  bool entered = el0_context_resume(id);
  execution_preserved(id);
  el0_context_info_t info;
  exception_frame_t pending, after;
  struct acceptance_control c;
  bool observed = el0_context_get_info(id, &info) &&
      el0_context_get_frame(id, &pending) && record(id, &c);
  check(entered && observed && info.state == EL0_CONTEXT_SYSCALL &&
        info.workload == EL0_WORKLOAD_APPLICATION && info.instance == owned[id] &&
        info.resumptions == phase && !info.yields && !info.result &&
        !info.kernel_failures && info.address_space_ok &&
        info.entered_root == info.address_space_root &&
        info.trapped_root == info.address_space_root &&
        info.restored_root == initial_mmu.ttbr0 &&
        pending.vector == 8 && pending.esr == 0x56000000 &&
        (pending.spsr & 0x1fU) == 0 &&
        (pending.spsr & 0x3c0U) == info.expected_daif &&
        pending.sp == pending.sp_el0 && !(pending.sp & 15U) &&
        pending.sp >= EL0_STACK_VA && pending.sp < EL0_STACK_TOP &&
        c.stack >= pending.sp && c.stack <= EL0_STACK_TOP - 32 &&
        pending.elr == APP_ORGOS_SYSCALL_RESUME, id,
        "actual wrapper SVC, linked continuation, aligned stack and roots");
  if (!entered || !observed || info.state != EL0_CONTEXT_SYSCALL)
    return false;
  check(c.mode == ACCEPTANCE_WRAPPERS && c.phase == phase && !c.failures &&
        c.verified == (1U << (phase - 1U)) - 1U &&
        c.initial == 5 && !c.zero && c.result == 47 &&
        (phase < 3 || c.context_id == id), id,
        "application consumed public API results, ID zero included");
  uint64_t expected[6] = {0};
  uint64_t operation = phase == 1 ? SYSCALL_NOP :
      phase == 2 ? SYSCALL_GET_CONTEXT_ID :
      phase == ACCEPTANCE_WRAPPER_CALLS ? SYSCALL_EXIT : SYSCALL_IPC_CALL;
  vaddr_t reply = APP_ACCEPTANCE_WRAPPER_BUFFER +
      offsetof(struct acceptance_wrapper_buffer, data);
  if (operation == SYSCALL_IPC_CALL) {
    expected[0] = IPC_ENDPOINT_ECHO;
    expected[1] = phase == 5 ? UINT64_MAX : IPC_ECHO;
    expected[2] = phase == 4 ? reply :
        phase == 6 || phase == 7 ? 0 : APP_ACCEPTANCE_CONSTANTS;
    expected[3] = phase == 6 || phase == 7 ? 0 : 16;
    expected[4] = phase == 7 || phase == 8 ? 0 :
        phase == 4 || phase == 5 ? c.stack +
            offsetof(struct acceptance_wrapper_buffer, data) : reply;
    expected[5] = phase == 7 || phase == 8 ? 0 : 16;
  }
  int32_t exit_status = id ? 23 : -17;
  if (operation == SYSCALL_EXIT)
    expected[0] = (uint64_t)(int64_t)exit_status;
  check(pending.x[8] == operation &&
        memcmp(pending.x, expected, sizeof(expected)) == 0, id,
        "actual wrapper operation, all arguments and empty canonicalisation");
  execution_snapshot(id);
  bool serviced = syscall_service(id);
  execution_preserved(id);
  observed = el0_context_get_info(id, &info) &&
      el0_context_get_frame(id, &after);
  bool exiting = operation == SYSCALL_EXIT;
  int64_t status = phase == 5 ? SYSCALL_ENOSYS :
      phase == 8 ? SYSCALL_ENOBUFS : SYSCALL_OK;
  uint64_t result = phase == 2 ? id : phase == 3 || phase == 4 ? 16 : 0;
  check(serviced && observed && !el0_context_syscall_owned(id) &&
        info.state == (exiting ? EL0_CONTEXT_EXITED : EL0_CONTEXT_YIELDED) &&
        info.completion_reason == (exiting ? EL0_COMPLETION_APPLICATION_EXIT :
            EL0_COMPLETION_NONE) &&
        info.exit_status == (exiting ? exit_status : 0) &&
        info.instance == owned[id] && !info.yields && !info.result &&
        !info.kernel_failures && info.address_space_ok, id,
        "production completion, signed EXIT retention and released claim");
  if (!serviced || !observed)
    return false;
  if (!exiting) {
    check(after.x[0] == (uint64_t)status && after.x[1] == result, id,
          "returning status/result and error zero result");
    after.x[0] = pending.x[0]; after.x[1] = pending.x[1];
    runtime_buffers(id, &c, phase);
  }
  check(memcmp(&after, &pending, sizeof(after)) == 0, id,
        "full saved frame preservation outside returning x0/x1");
  if (exiting) {
    // Fixed trusted oracle, before any reuse. Never broaden EXITED copies.
    memcpy(&c, (const unsigned char *)application_data_backing(id) +
        (APP_ACCEPTANCE_CONTROL - EL0_APP_DATA_VA), sizeof(c));
    check(c.phase == ACCEPTANCE_WRAPPER_CALLS && !c.failures &&
          c.verified == 255 && c.context_id == id, id,
          "resumed application verified all wrapper replies before EXIT");
    snapshot();
    check(!el0_context_resume(id) && !syscall_resume(id) &&
          !syscall_service(id) && !el0_context_syscall_exit(id, 0) &&
          !el0_context_syscall_complete(id, 0, 0) &&
          !user_memory_copy_from(id, &c, APP_ACCEPTANCE_CONTROL, sizeof(c)),
          id, "successful wrapper EXIT cannot resume or regain copy access");
    unchanged(id); unchanged(1U - id);
    console_printf("  Runtime context %u: EXITED status %d, verified 0xff\n",
                   id, (int)exit_status);
  }
  usb_service();
  console_midi_service();
  execution_environment();
  return true;
}

void application_runtime_test(void) {
  if (!el0_diag_idle_ready() || !el0_diag_contexts_empty()) {
    console_puts("Application runtime test refused: require idle mappings "
                 "and both contexts EMPTY.\n");
    return;
  }
  checks = failures = 0;
  memset(owned, 0, sizeof(owned));
  mmu_get_info(&initial_mmu);
  if (!execution_start(0, ACCEPTANCE_WRAPPERS, 0) ||
      !execution_start(1, ACCEPTANCE_WRAPPERS, 1) || !runtime_step(0, 1))
    goto cleanup;
  for (unsigned int phase = 1; phase <= 4; phase++)
    if (!runtime_step(1, phase))
      goto cleanup;
  for (unsigned int phase = 2; phase <= ACCEPTANCE_WRAPPER_CALLS; phase++)
    if (!runtime_step(0, phase))
      goto cleanup;
  for (unsigned int phase = 5; phase <= ACCEPTANCE_WRAPPER_CALLS; phase++)
    if (!runtime_step(1, phase))
      goto cleanup;
cleanup:
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    el0_context_info_t info;
    if (owned[id] && el0_context_get_info(id, &info) &&
        info.instance == owned[id]) {
      if (el0_context_syscall_owned(id))
        check(el0_context_syscall_complete(id, SYSCALL_EINVAL, 0), id,
              "release only this runtime test's claim");
      execution_reset(id);
    }
  }
  execution_environment();
  check(el0_diag_contexts_empty(), 0, "runtime cleanup leaves both slots EMPTY");
  console_printf("Application runtime test: %s (%u checks, %u failures)\n",
                 failures ? "FAIL" : "PASS", checks, failures);
}


#else
void application_runtime_test(void) {
  console_puts("Application runtime: UNAVAILABLE (acceptance contract).\n");
}

void application_execution_test(void) {
  console_puts("Application execution: UNAVAILABLE (acceptance contract).\n");
}

void application_termination_test(void) {
  console_puts("Application termination: UNAVAILABLE (acceptance contract).\n");
}
#endif

#if APPLICATION_STARTUP_DIAGNOSTICS
#include "ipc_abi.h"

// No application-specific metadata or writable workload protocol is needed.
// Eight EL0 returns per run bound steps, not time spent before a trap.
enum { STARTUP_STEPS = 8 };
// Observed public buffer addresses only; no application metadata/control ABI.
static struct { vaddr_t constants, data, stack; } startup_buffers[2];

static bool startup_admit(unsigned int id) {
  execution_snapshot(id);
  bool ok = remember(id, el0_context_start_application(id));
  execution_preserved(id);
  if (!ok)
    return false;
  initialised(id);
  el0_context_info_t info;
  check(el0_context_get_info(id, &info) && !info.resumptions && !info.yields &&
        !info.result && !info.kernel_failures && !info.entered_root &&
        !info.trapped_root && !info.restored_root, id,
        "fresh startup counters and cleared completion observations");
  return true;
}

static bool startup_step(unsigned int id, unsigned int step) {
  if (step < 1 || step > STARTUP_STEPS)
    return false;
  execution_snapshot(id);
  bool entered = el0_context_resume(id);
  execution_preserved(id);
  el0_context_info_t info;
  exception_frame_t pending, after;
  bool observed = el0_context_get_info(id, &info) &&
      el0_context_get_frame(id, &pending);
  bool valid = entered && observed && info.state == EL0_CONTEXT_SYSCALL &&
      info.workload == EL0_WORKLOAD_APPLICATION && info.instance == owned[id] &&
      info.resumptions == step && !info.yields && !info.result &&
      !info.kernel_failures && info.address_space_ok &&
      info.entered_root == info.address_space_root &&
      info.trapped_root == info.address_space_root &&
      info.restored_root == initial_mmu.ttbr0 &&
      pending.vector == 8 && pending.esr == 0x56000000 &&
      (pending.spsr & 0x1fU) == 0 &&
      (pending.spsr & 0x3c0U) == info.expected_daif &&
      pending.sp == pending.sp_el0 && !(pending.sp & 15U) &&
      pending.sp >= application_image.stack.start &&
      pending.sp < application_image.stack.end &&
      pending.elr >= application_image.text.start + 4 &&
      pending.elr < application_image.text.end && !(pending.elr & 3U);
  check(valid, id, "startup SVC frame, instance, bounded step, stack and roots");
  if (!valid)
    return false;
  uint32_t instruction;
  memcpy(&instruction, application_image.text.backing +
      (pending.elr - 4 - application_image.text.start), sizeof(instruction));
  bool exiting = step == STARTUP_STEPS;
  int32_t status = id ? 0 : -23;
  uint64_t operation = exiting ? SYSCALL_EXIT :
      step == 2 ? SYSCALL_GET_CONTEXT_ID :
      step >= 4 ? SYSCALL_IPC_CALL : SYSCALL_NOP;
  uint64_t arguments[6] = {0};
  if (exiting)
    arguments[0] = (uint64_t)(int64_t)status;
  if (operation == SYSCALL_IPC_CALL) {
    arguments[0] = IPC_ENDPOINT_ECHO;
    arguments[1] = step == 6 ? UINT64_MAX : IPC_ECHO;
    if (step == 4) {
      vaddr_t request = pending.x[2], reply = pending.x[4];
      valid = request >= application_image.constants.start &&
          request <= application_image.constants.end &&
          16 <= application_image.constants.end - request &&
          reply >= application_image.writable.start &&
          reply <= application_image.writable.end - 16 && (reply & 7U) == 3 &&
          user_memory_validate(id, request, 16, USER_MEMORY_READ) &&
          user_memory_validate(id, reply, 16, USER_MEMORY_WRITE);
      check(valid, id, "immutable request and unaligned private reply");
      if (!valid)
        return false;
      startup_buffers[id].constants = request;
      startup_buffers[id].data = reply;
      if (startup_buffers[1U - id].data)
        check(startup_buffers[1U - id].data == reply &&
              startup_buffers[1U - id].constants == request, id,
              "same buffer VAs across independent application backings");
      arguments[2] = request;
      arguments[4] = reply;
    } else if (step == 5) {
      vaddr_t reply = pending.x[4];
      valid = reply >= pending.sp && reply <= application_image.stack.end - 16 &&
          (reply & 7U) == 3 &&
          user_memory_validate(id, reply, 16, USER_MEMORY_WRITE);
      check(valid, id, "ordinary unaligned live stack reply");
      if (!valid)
        return false;
      startup_buffers[id].stack = reply;
      arguments[2] = startup_buffers[id].data;
      arguments[4] = reply;
    } else if (step == 6) {
      arguments[2] = startup_buffers[id].stack;
      arguments[4] = startup_buffers[id].data;
    }
    if (step != 7)
      arguments[3] = arguments[5] = 16;
  }
  valid = instruction == 0xd4000001 && pending.x[8] == operation &&
      memcmp(pending.x, arguments, sizeof(arguments)) == 0;
  check(valid, id, "actual runtime SVC and expected operation/arguments");
  if (!valid)
    return false;
  execution_snapshot(id);
  bool serviced = syscall_service(id);
  execution_preserved(id);
  valid = serviced && el0_context_get_info(id, &info) &&
      el0_context_get_frame(id, &after) && !el0_context_syscall_owned(id) &&
      info.state == (exiting ? EL0_CONTEXT_EXITED : EL0_CONTEXT_YIELDED) &&
      info.completion_reason == (exiting ? EL0_COMPLETION_APPLICATION_EXIT :
          EL0_COMPLETION_NONE) && info.exit_status == (exiting ? status : 0) &&
      info.instance == owned[id] && info.resumptions == step &&
      !info.yields && !info.result && !info.kernel_failures &&
      info.address_space_ok;
  check(valid, id, "production completion, exact signed status and claim release");
  if (!valid)
    return false;
  if (!exiting) {
    int64_t expected_status = step == 6 ? SYSCALL_ENOSYS : SYSCALL_OK;
    uint64_t expected_result = step == 2 ? id : step == 4 || step == 5 ? 16 : 0;
    check(after.x[0] == (uint64_t)expected_status &&
          after.x[1] == expected_result, id,
          "returning NOP/ID/echo/error/empty results");
    after.x[0] = pending.x[0]; after.x[1] = pending.x[1];
  }
  check(memcmp(&after, &pending, sizeof(after)) == 0, id,
        "saved frame retained outside returning x0/x1");
  if (exiting) {
    unsigned char byte;
    snapshot();
    check(!el0_context_resume(id) && !syscall_resume(id) &&
          !syscall_service(id) && !el0_context_owns_stack(id) &&
          !user_memory_copy_from(id, &byte, application_image.writable.start, 1),
          id, "EXITED rejects resumption/service and controlled reads");
    unchanged(id); unchanged(1U - id);
    console_printf("  Startup context %u: EXITED status %d (%s)\n", id,
        (int)status, id ? "explicit exit" : "main return");
  }
  usb_service();
  console_midi_service();
  execution_environment();
  return true;
}

void application_startup_test(void) {
  if (!el0_diag_idle_ready() || !el0_diag_contexts_empty()) {
    console_puts("Application startup test refused: require idle mappings "
                 "and both contexts EMPTY.\n");
    return;
  }
  checks = failures = 0;
  memset(owned, 0, sizeof(owned));
  memset(startup_buffers, 0, sizeof(startup_buffers));
  mmu_get_info(&initial_mmu);
  if (!startup_admit(0) || !startup_admit(1))
    goto cleanup;
  el0_context_info_t first, second;
  check(el0_context_get_info(0, &first) &&
        el0_context_get_info(1, &second) &&
        first.instance != second.instance &&
        first.physical_data != second.physical_data &&
        first.physical_stack != second.physical_stack &&
        first.address_space_root != second.address_space_root, 0,
        "independent instance identities, writable/stack backing and roots");
  if (!startup_step(0, 1))
    goto cleanup;
  for (unsigned int step = 1; step < STARTUP_STEPS; step++)
    if (!startup_step(1, step))
      goto cleanup;
  for (unsigned int step = 2; step <= STARTUP_STEPS; step++)
    if (!startup_step(0, step))
      goto cleanup;
  uint64_t previous = owned[0];
  if (!startup_admit(0)) // Direct EXITED restart, peer remains YIELDED.
    goto cleanup;
  check(owned[0] > previous, 0, "direct EXITED restart has fresh identity");
  for (unsigned int step = 1; step <= STARTUP_STEPS; step++)
    if (!startup_step(0, step))
      goto cleanup;
  if (!startup_step(1, STARTUP_STEPS))
    goto cleanup;
cleanup:
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    el0_context_info_t info;
    if (owned[id] && el0_context_get_info(id, &info) &&
        info.instance == owned[id]) {
      if (el0_context_syscall_owned(id))
        check(el0_context_syscall_complete(id, SYSCALL_EINVAL, 0), id,
              "release only this startup test's claim");
      execution_snapshot(id);
      reset(id);
      execution_preserved(id);
    }
  }
  execution_environment();
  check(el0_diag_contexts_empty(), 0, "startup cleanup leaves both slots EMPTY");
  console_printf("Application startup test: %s (%u checks, %u failures)\n",
                 failures ? "FAIL" : "PASS", checks, failures);
}
#else
void application_startup_test(void) {
  console_puts("Application startup: UNAVAILABLE (runtime_test contract).\n");
}
#endif
