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

#include "application_diag_support.h"

static void diagnostic_svc_policy(unsigned int id) {
  extern char el0_context_program_resume[], syscall_diag_exit_resume[];
  el0_context_info_t info;
  el0_context_get_info(id, &info);
  exception_frame_t frame = {.elr = (uintptr_t)el0_context_program_resume,
                            .esr = 0x56000040};
  app_diag_check(el0_context_classify_svc(EL0_WORKLOAD_DIAGNOSTIC, &frame) ==
            EL0_CONTEXT_TRAP_YIELD &&
        el0_context_classify_svc(info.workload, &frame) ==
            EL0_CONTEXT_TRAP_FAULT, id, "synthetic diagnostic yield identity");
  frame.esr = 0x56000041;
  app_diag_check(el0_context_classify_svc(EL0_WORKLOAD_DIAGNOSTIC, &frame) ==
            EL0_CONTEXT_TRAP_EXIT &&
        el0_context_classify_svc(info.workload, &frame) ==
            EL0_CONTEXT_TRAP_FAULT, id, "synthetic diagnostic exit identity gate");
  frame.elr = (uintptr_t)syscall_diag_exit_resume;
  app_diag_check(el0_context_classify_svc(EL0_WORKLOAD_DIAGNOSTIC, &frame) ==
            EL0_CONTEXT_TRAP_EXIT &&
        el0_context_classify_svc(info.workload, &frame) ==
            EL0_CONTEXT_TRAP_FAULT, id, "synthetic exact-site identity gate");
}

#if APPLICATION_ACCEPTANCE_DIAGNOSTICS
static void completed(unsigned int id) {
  el0_context_info_t info;
  exception_frame_t frame;
  app_diag_check(el0_context_get_info(id, &info) &&
      info.state == EL0_CONTEXT_YIELDED &&
      info.workload == EL0_WORKLOAD_APPLICATION &&
      info.instance == app_diag.owned[id] &&
      info.resumptions == 1 && !info.yields && !info.result &&
      !info.kernel_failures && info.address_space_ok &&
      info.entered_root == info.address_space_root &&
      info.trapped_root == info.address_space_root &&
      info.restored_root == app_diag.initial_mmu.ttbr0, id,
      "one application entry and syscall suspension, not diagnostic yield/exit");
  app_diag_check(el0_context_get_frame(id, &frame) &&
      frame.x[0] == SYSCALL_OK &&
      frame.x[1] == 0 && frame.x[8] == SYSCALL_NOP &&
      frame.elr >= application_image.text.start &&
      frame.elr < application_image.text.end &&
      (frame.spsr & 0x1fU) == 0 && frame.sp == frame.sp_el0 &&
      (frame.spsr & 0x3c0U) == info.expected_daif &&
      frame.sp == application_image.stack.end, id,
      "NOP status/result and post-SVC frame (BRK never resumed)");
  app_diag_idle();
}

#endif

void application_admission_test(unsigned int id) {
  if (id >= EL0_CONTEXT_COUNT || !el0_diag_idle_ready() ||
      !el0_diag_contexts_empty()) {
    console_puts("Application admission test refused: require valid ID, "
                 "idle mappings and both contexts EMPTY.\n");
    return;
  }
  app_diag_begin("admission");
  unsigned int peer = 1U - id;
  bool claimed = false;
  el0_context_info_t info;
  extern char __el0_text_start[];
  exception_frame_t diagnostic = {.elr = (uintptr_t)__el0_text_start,
      .sp = EL0_STACK_TOP, .sp_el0 = EL0_STACK_TOP};
  app_diag_snapshot();
  app_diag_check(!el0_context_start_application(EL0_CONTEXT_COUNT) &&
        !el0_context_start_application(UINT32_MAX), id, "invalid IDs reject");
  diagnostic.elr = application_image.entry;
  app_diag_check(!el0_context_start(id, &diagnostic), id,
        "diagnostic API rejects application entry");
  diagnostic.elr = (uintptr_t)__el0_text_start;
  app_diag_unchanged(id); app_diag_unchanged(peer);
  paddr_t rejected_pa;
  const mmu_address_space_t *space = mmu_context_address_space(id);
  app_diag_check(!kernel_user_instruction_valid(space,
      application_image.entry + 1,
                                      &rejected_pa) &&
        !kernel_user_instruction_valid(space, application_image.text.end,
                                      &rejected_pa) &&
        (application_image.text.end == EL0_APP_TEXT_TOP ||
         !kernel_user_instruction_valid(space, EL0_APP_TEXT_TOP - 4,
                                        &rejected_pa)), id,
        "unaligned entry and application padding/capacity reject");
  // Both contexts are test-owned. Keep a READY peer around each entry.
  if (!app_diag_remember(peer, el0_context_start_application(peer)))
    goto cleanup;
  app_diag_initialised(peer);
  memset(application_data_backing(id), 0xa5, EL0_APP_PAGE_SIZE);
  memset(el0_stack_backing(id), 0x5a, EL0_APP_PAGE_SIZE);
  app_diag_snapshot();
  if (!app_diag_remember(id, el0_context_start_application(id)))
    goto cleanup;
  app_diag_initialised(id);
  app_diag_unchanged(peer);
  diagnostic_svc_policy(id);
  app_diag_snapshot();
  app_diag_check(!el0_context_start_application(id) &&
        !el0_context_start(id, &diagnostic) &&
        !el0_context_diag_resume(id), id, "owned/diagnostic resume rejection");
  el0_test_result_t serial;
  app_diag_check(!el0_test_run(&serial), id,
      "serial EL0 refuses owned context 0");
  app_diag_unchanged(id); app_diag_unchanged(peer);
  unsigned char byte;
  app_diag_check(user_memory_validate(id, EL0_STACK_VA, 1,
      USER_MEMORY_WRITE) &&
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
    app_diag_check(false, id, "raw production entry");
    goto cleanup;
  }
  el0_context_get_info(id, &info);
  app_diag_check(info.state == EL0_CONTEXT_SYSCALL, id,
      "real svc #0 captured");
  // Make the peer genuinely available, so the following rejection proves
  // claim exclusion rather than merely retesting a busy slot.
  if (!app_diag_reset(peer))
    goto cleanup;
  el0_syscall_request_t call;
  if (!(claimed = el0_context_syscall_begin(id, &call))) {
    app_diag_check(false, id, "claim captured syscall");
    goto cleanup;
  }
  app_diag_check(call.operation == SYSCALL_NOP &&
        app_diag_zero(call.arguments, sizeof(call.arguments)), id,
            "captured NOP ABI");
  app_diag_snapshot();
  app_diag_check(!el0_context_start_application(id) &&
        !el0_context_start_application(peer) &&
        !el0_context_start(peer, &diagnostic) && !el0_context_reset(peer) &&
        !el0_context_resume(peer), id, "claim excludes slot mutation");
  app_diag_unchanged(id); app_diag_unchanged(peer);
  bool complete = el0_context_syscall_complete(id, SYSCALL_OK, 0);
  app_diag_check(complete, id, "complete claimed call exactly once");
  claimed = !complete;
  if (!complete)
    goto cleanup;
  completed(id);
  if (!app_diag_remember(peer, el0_context_start_application(peer)))
    goto cleanup;
  app_diag_initialised(peer);
  if (!app_diag_reset(id))
    goto cleanup;
  app_diag_snapshot();
  if (!app_diag_remember(id, el0_context_start_application(id)))
    goto cleanup;
  app_diag_initialised(id);
  app_diag_check(syscall_resume(id), id,
      "production NOP dispatch and completion");
  completed(id);
  app_diag_unchanged(peer);
#endif
  // Reset the inspected application; acceptance stopped after its NOP.
  if (!app_diag_reset(id))
    goto cleanup;
  if (!app_diag_remember(id, el0_context_start(id, &diagnostic)))
    goto cleanup;
  app_diag_check(app_diag_zero(application_data_backing(id),
      EL0_APP_PAGE_SIZE) &&
        app_diag_zero(el0_stack_backing(id), EL0_APP_PAGE_SIZE), id,
        "application-to-diagnostic reuse scrubs without template");
  if (!app_diag_reset(id))
    goto cleanup;
  if (!app_diag_remember(id, el0_context_diag_start(id,
      EL0_CONTEXT_DIAG_NORMAL)))
    goto cleanup;
  bool exited = true;
  for (unsigned int n = 0; n < EL0_CONTEXT_SLICES && exited; n++)
    exited = el0_context_diag_resume(id);
  el0_context_get_info(id, &info);
  app_diag_check(exited && info.state == EL0_CONTEXT_EXITED, id,
        "diagnostic completes before direct application reuse");
  uint64_t previous_instance = info.instance;
  app_diag_snapshot();
  diagnostic.elr = application_image.entry;
  app_diag_check(!el0_context_start(id, &diagnostic), id,
        "rejected diagnostic admission retains EXITED evidence");
  app_diag_unchanged(id); app_diag_unchanged(peer);
  if (!app_diag_remember(id, el0_context_start_application(id)))
    goto cleanup;
  app_diag_initialised(id);
  el0_context_get_info(id, &info);
  app_diag_check(info.instance == previous_instance + 1U, id,
        "rejection consumes no instance ID");
  memset(application_data_backing(id), 0xa5, EL0_APP_PAGE_SIZE);
  memset(el0_stack_backing(id), 0x5a, EL0_APP_PAGE_SIZE);
  if (!app_diag_reset(id) || !app_diag_remember(id,
      el0_context_start_application(id)))
    goto cleanup;
  app_diag_initialised(id);
  if (!app_diag_reset(id) ||
      !app_diag_remember(id, el0_context_diag_start(id,
          EL0_CONTEXT_DIAG_FAULT)))
    goto cleanup;
  bool faulted = el0_context_diag_resume(id) && el0_context_diag_resume(id);
  el0_context_get_info(id, &info);
  app_diag_check(faulted && info.state == EL0_CONTEXT_FAULTED, id,
        "existing diagnostic produces retained fault");
  app_diag_snapshot();
  app_diag_check(!el0_context_start_application(id), id,
        "FAULTED application admission rejects without reset");
  app_diag_unchanged(id); app_diag_unchanged(peer);
cleanup:
  if (claimed)
    app_diag_check(el0_context_syscall_complete(id, SYSCALL_OK, 0), id,
          "release this test's service claim");
  for (unsigned int slot = 0; slot < EL0_CONTEXT_COUNT; slot++)
    if (app_diag.owned[slot])
      app_diag_reset(slot);
  app_diag_idle();
  console_puts("Diagnostic SVC checks: synthetic classification; no executed "
               "cross-region branch. Transition guards: source-inspected.\n");
#if !APPLICATION_ACCEPTANCE_DIAGNOSTICS
  console_puts("Acceptance admission execution: UNAVAILABLE (no contract).\n");
#endif
  console_printf("Application admission "
#if !APPLICATION_ACCEPTANCE_DIAGNOSTICS
      "generic "
#endif
      "context %u: %s "
      "(%u checks, %u failures)\n", id, app_diag.failures ? "FAIL" : "PASS",
      app_diag.checks, app_diag.failures);
}
