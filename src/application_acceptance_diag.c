// SPDX-License-Identifier: MIT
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

#include "usb.h"
#include "console_midi.h"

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
  if (!app_diag_start(id))
    return false;
  struct acceptance_control control = {.mode = mode, .target = target,
      .private_end = application_image.writable.end};
  app_diag_execution_snapshot(id);
  bool ok = user_memory_copy_to(id, APP_ACCEPTANCE_CONTROL, &control,
      sizeof(control));
  app_diag_check(ok, id,
      "private diagnostic mode, no entry/register ABI change");
  app_diag_execution_preserved(id);
  return ok;
}

static bool execution_reset(unsigned int id) {
  app_diag_execution_snapshot(id);
  bool ok = app_diag_reset(id);
  app_diag_execution_preserved(id);
  return ok;
}

static bool record(unsigned int id, struct acceptance_control *control) {
  bool ok = user_memory_copy_from(id, control, APP_ACCEPTANCE_CONTROL,
                                 sizeof(*control));
  app_diag_check(ok, id,
      "observe application results through controlled copies");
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
__attribute__((noinline)) static bool execution_service(unsigned int id,
    unsigned long phase,
    const exception_frame_t *pending) {
  unsigned char data[EL0_APP_PAGE_SIZE];
  bool rejected = phase >= 5 && phase <= 9;
  if (rejected && !user_memory_copy_from(id, data,
        application_image.writable.start, sizeof(data))) {
    app_diag_check(false, id, "snapshot rejected IPC destination");
    return false;
  }
  app_diag_execution_snapshot(id);
  bool ok = syscall_service(id); // Actual captured registers, production IPC.
  app_diag_execution_preserved(id);
  exception_frame_t after;
  el0_context_info_t info;
  bool observed = el0_context_get_frame(id, &after) &&
      el0_context_get_info(id, &info);
  int64_t status = rejected ? SYSCALL_EFAULT : SYSCALL_OK;
  uint64_t length = phase >= 2 && phase <= 4 ? 16 : 0;
  app_diag_check(ok && observed && info.state == EL0_CONTEXT_YIELDED &&
        !el0_context_syscall_owned(id) && after.x[0] == (uint64_t)status &&
        after.x[1] == length, id,
            "production syscall status/result/completion");
  if (observed) {
    after.x[0] = pending->x[0]; after.x[1] = pending->x[1];
    app_diag_check(memcmp(&after, pending, sizeof(after)) == 0, id,
          "completion changes only x0/x1, not PC/SP/PSTATE/preserved registers");
  }
  if (rejected)
    app_diag_check(private_matches(id, data), id,
          "rejected IPC preserves complete caller data/unused capacity");
  return ok && observed;
}

static bool execution_step(unsigned int id, unsigned long phase) {
  app_diag_execution_snapshot(id);
  bool ok = el0_context_resume(id);
  app_diag_execution_preserved(id);
  el0_context_info_t info;
  exception_frame_t pending;
  struct acceptance_control c;
  bool observed = el0_context_get_info(id, &info) &&
      el0_context_get_frame(id, &pending) && record(id, &c);
  app_diag_check(ok && observed, id,
      "bounded real EL0 entry and result observation");
  if (!ok || !observed)
    return false;
  unsigned long initial = 0, zero_value = 0;
  bool globals = user_memory_copy_from(id, &initial,
      APP_ACCEPTANCE_INITIALISED, sizeof(initial)) &&
      user_memory_copy_from(id, &zero_value, APP_ACCEPTANCE_ZERO,
                            sizeof(zero_value));
  uint64_t verified = phase == 1 ? 0 :
      256U | ((1U << (phase - 2U)) - 1U);
  app_diag_check(c.phase == phase && !c.failures && c.verified == verified &&
        c.initial == 5 && !c.zero && c.result == 47 && globals &&
        initial == (phase == 1 ? 6U : 7U) &&
        zero_value == (phase == 1 ? 47U : 48U), id,
        "C calculation, initial globals, persistent state and consumed replies");
  app_diag_check(info.state == EL0_CONTEXT_SYSCALL &&
        info.workload == EL0_WORKLOAD_APPLICATION &&
            info.instance == app_diag.owned[id] &&
        info.resumptions == phase && !info.yields && !info.result &&
        !info.kernel_failures && info.address_space_ok &&
        info.entered_root == info.address_space_root &&
        info.trapped_root == info.address_space_root &&
        info.restored_root == app_diag.initial_mmu.ttbr0 &&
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
  app_diag_check(pending.x[8] == operation, id,
      "application-originated syscall operation");
  if (operation == SYSCALL_NOP) {
    bool canonical = true;
    for (unsigned int n = 0; n < 6; n++)
      canonical &= pending.x[n] == 0;
    app_diag_check(canonical, id,
        "application supplied canonical NOP arguments");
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
    app_diag_check(pending.x[0] == IPC_ENDPOINT_ECHO &&
        pending.x[1] == IPC_ECHO &&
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
  app_diag_execution_environment();
  return serviced;
}

static void execution_phase(const char *name, unsigned int previous) {
  console_printf("Application execution %s: %s\n", name,
                 app_diag.failures == previous ? "PASS" : "FAIL");
}

static bool execution_fault(unsigned int id, unsigned long mode) {
  extern char el0_context_program_resume[];
  vaddr_t target = mode == ACCEPTANCE_STORE_TEXT ? APP_ACCEPTANCE_ENTRY :
      mode == ACCEPTANCE_STORE_CONSTANT ||
          mode == ACCEPTANCE_EXECUTE_CONSTANT ?
          APP_ACCEPTANCE_CONSTANTS :
      mode == ACCEPTANCE_GUARD ? EL0_STACK_GUARD_VA :
      mode == ACCEPTANCE_EXECUTE_DATA ? application_image.writable.start :
      mode == ACCEPTANCE_PEER_ALIAS ? application_data_physical(1U - id) :
          (uintptr_t)el0_context_program_resume - 4;
  if (!execution_start(1U - id, ACCEPTANCE_EXECUTE, 0) ||
      !execution_step(1U - id, 1) || !execution_start(id, mode, target))
    return false;
  uint64_t instance = app_diag.owned[id];
  app_diag_execution_snapshot(id);
  bool ok = el0_context_resume(id);
  app_diag_execution_preserved(id);
  el0_context_fault_t fault;
  el0_context_info_t info;
  bool got = el0_context_get_fault(id, &fault) &&
      el0_context_get_info(id, &info);
  bool fetch = mode == ACCEPTANCE_EXECUTE_DATA ||
      mode == ACCEPTANCE_EXECUTE_CONSTANT;
  bool store = mode == ACCEPTANCE_STORE_TEXT ||
      mode == ACCEPTANCE_STORE_CONSTANT;
  vaddr_t pc = fetch ? target : store ? APP_ACCEPTANCE_STORE :
      mode == ACCEPTANCE_DIAGNOSTIC_SVC ? target + 4 : APP_ACCEPTANCE_LOAD;
  app_diag_check(ok && got && info.state == EL0_CONTEXT_FAULTED &&
        info.workload == EL0_WORKLOAD_APPLICATION &&
            info.instance == instance &&
        info.resumptions == 1 && !info.yields && !info.result &&
        info.address_space_ok && !info.kernel_failures &&
        info.entered_root == info.address_space_root &&
        info.trapped_root == info.address_space_root &&
        info.restored_root == app_diag.initial_mmu.ttbr0 &&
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
        (unsigned long long)fault.frame.esr,
            (unsigned long long)fault.frame.far,
        (unsigned long long)target);
  if (got && mode == ACCEPTANCE_DIAGNOSTIC_SVC) {
    app_diag_check(fault.frame.esr == 0x56000040 && !fault.far_valid &&
          el0_context_classify_svc(EL0_WORKLOAD_DIAGNOSTIC, &fault.frame) ==
              EL0_CONTEXT_TRAP_YIELD &&
          el0_context_classify_svc(info.workload, &fault.frame) ==
              EL0_CONTEXT_TRAP_FAULT, id,
          "executed valid diagnostic SVC rejected by application identity");
  } else if (got) {
    unsigned int fsc = mode == ACCEPTANCE_GUARD ? 5U :
        mode == ACCEPTANCE_PEER_ALIAS ? kernel_user_alias_fault(target) : 15U;
    app_diag_check(fsc && (fault.frame.esr >> 26) == (fetch ? 0x20U : 0x24U) &&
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
  app_diag_check(app_diag.owned[id] > instance, id,
      "fresh restart identity after retained fault");
  return execution_reset(id) && execution_reset(1U - id) && ok && got;
}

void application_execution_test(void) {
  if (!el0_diag_idle_ready() || !el0_diag_contexts_empty()) {
    console_puts("Application execution test refused: require idle mappings "
                 "and both contexts EMPTY.\n");
    return;
  }
  app_diag_begin("execution");
  unsigned int previous = app_diag.failures;
  if (!application_image_valid() ||
      application_image.text.mapping_end - application_image.text.start !=
          EL0_APP_PAGE_SIZE ||
      application_image.constants.mapping_end - application_image.constants.start !=
          EL0_APP_PAGE_SIZE) {
    app_diag_check(false, 0, "bounded immutable snapshot capacities");
    goto cleanup;
  }
  previous = app_diag.failures;
  if (!execution_start(0, ACCEPTANCE_EXECUTE, 0) ||
      !execution_start(1, ACCEPTANCE_EXECUTE, 0))
    goto cleanup;
  app_diag_check(app_diag.owned[0] && app_diag.owned[1] &&
      app_diag.owned[0] != app_diag.owned[1] &&
        application_data_physical(0) != application_data_physical(1) &&
        el0_stack_physical(0) != el0_stack_physical(1), 0,
        "unique instances, shared immutable VAs, distinct private backing");
  if (!execution_step(0, 1) || !execution_step(0, 2) || !execution_step(1, 1))
    goto cleanup;
  execution_phase("independent C calculation", previous);
  execution_phase("persistent application state", previous);
  execution_phase("asymmetric instances and isolation", previous);
  previous = app_diag.failures;
  // Deliberately unequal histories, then alternate bounded production steps.
  for (unsigned int phase = 2; phase <= ACCEPTANCE_COMPLETE; phase++) {
    if ((phase >= 3 && !execution_step(0, phase)) || !execution_step(1, phase))
      goto cleanup;
  }
  execution_phase("genuine application IPC", previous);
  execution_phase("application-side reply consumption", previous);
  execution_phase("rejected application IPC buffers", previous);
  previous = app_diag.failures;
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    uint64_t old = app_diag.owned[id];
    if (!execution_reset(id) || !execution_start(id, ACCEPTANCE_EXECUTE, 0))
      goto cleanup;
    app_diag_check(app_diag.owned[id] > old, id,
        "fresh restart after successful completion");
  }
  if (!execution_reset(0) || !execution_reset(1))
    goto cleanup;
  execution_phase("successful reset/restart/template restoration", previous);
  const char *names[] = {"text store", "constant store", "stack guard",
      "private data XN", "constant XN", "peer data alias", "workload policy"};
  for (unsigned int mode = ACCEPTANCE_STORE_TEXT; mode <= ACCEPTANCE_DIAGNOSTIC_SVC;
       mode++) {
    previous = app_diag.failures;
    for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++)
      if (!execution_fault(id, mode)) {
        app_diag_check(false, id, "mandatory fault/restart phase incomplete");
        goto cleanup;
      }
    execution_phase(names[mode - ACCEPTANCE_STORE_TEXT], previous);
  }
cleanup:
  previous = app_diag.failures;
  // Release any test-owned claim before resetting either peer.
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    el0_context_info_t info;
    if (app_diag.owned[id] && el0_context_get_info(id, &info) &&
        info.instance == app_diag.owned[id] && el0_context_syscall_owned(id))
      app_diag_check(el0_context_syscall_complete(id, SYSCALL_EINVAL, 0), id,
            "release only test-owned claim");
  }
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    if (app_diag.owned[id]) {
      execution_reset(id);
    }
  }
  app_diag_execution_environment();
  app_diag_check(el0_diag_contexts_empty(), 0,
      "final EMPTY slots and released ownership");
  execution_phase("final environment restoration", previous);
  console_printf("Application execution test: %s (%u checks, %u failures)\n",
                 app_diag.failures ? "FAIL" : "PASS", app_diag.checks,
                     app_diag.failures);
}

// Reuse admission's snapshots and ownership; no additional page buffers.
static bool termination_step(unsigned int id, int32_t status, bool rejected) {
  app_diag_snapshot();
  bool entered = el0_context_resume(id);
  app_diag_unchanged(1U - id);
  exception_frame_t pending, after;
  el0_context_info_t info;
  struct acceptance_control c;
  bool observed = el0_context_get_frame(id, &pending) && record(id, &c);
  app_diag_check(entered && observed && pending.x[8] == SYSCALL_EXIT &&
        pending.elr == APP_ACCEPTANCE_CALL_RESUME &&
        pending.x[0] == (rejected ? UINT64_C(0xffffffff) :
            (uint64_t)(int64_t)status) && !pending.x[1] && !pending.x[2] &&
        !pending.x[3] && !pending.x[4] && !pending.x[5] &&
        c.phase == (rejected ? 1U : 2U) && !c.failures, id,
        "actual application EXIT registers, continuation and phase");
  if (!entered || !observed)
    return false;
  app_diag_snapshot();
  bool serviced = syscall_service(id);
  app_diag_unchanged(1U - id);
  bool valid = el0_context_get_info(id, &info) &&
      el0_context_get_frame(id, &after);
  app_diag_check(serviced && valid && !el0_context_syscall_owned(id) &&
        info.state == (rejected ? EL0_CONTEXT_YIELDED : EL0_CONTEXT_EXITED) &&
        info.completion_reason == (rejected ? EL0_COMPLETION_NONE :
            EL0_COMPLETION_APPLICATION_EXIT) &&
        info.exit_status == (rejected ? 0 : status) &&
        info.instance == app_diag.owned[id] && !info.yields && !info.result &&
        !info.kernel_failures && info.address_space_ok, id,
        "completion state, signed status, unchanged counters and claim release");
  if (rejected) {
    app_diag_check(after.x[0] == (uint64_t)(int64_t)SYSCALL_EINVAL &&
        !after.x[1],
        id, "recoverable EXIT error and zero result");
    after.x[0] = pending.x[0]; after.x[1] = pending.x[1];
  }
  app_diag_check(valid && memcmp(&after, &pending, sizeof(after)) == 0, id,
        "captured frame preserved (returning rejection changes only x0/x1)");
  // Trusted diagnostic oracle: controlled copies deliberately reject EXITED.
  memcpy(&c, (const unsigned char *)application_data_backing(id) +
      (APP_ACCEPTANCE_CONTROL - EL0_APP_DATA_VA), sizeof(c));
  app_diag_check(c.phase == (rejected ? 1U : 2U) && !c.failures &&
        (rejected || c.mode != ACCEPTANCE_EXIT_REJECT || c.verified == 1),
        id, "no unexpected return; application consumed prior rejection");
  if (!rejected) {
    app_diag_snapshot();
    app_diag_check(!syscall_resume(id) && !el0_context_resume(id) &&
          !syscall_service(id) && !el0_context_syscall_exit(id, 0) &&
          !el0_context_syscall_complete(id, 0, 0) &&
          !el0_context_owns_stack(id) &&
          !user_memory_validate(id, EL0_STACK_VA, 1, USER_MEMORY_READ) &&
          !user_memory_copy_from(id, &c, EL0_APP_DATA_VA, sizeof(c)) &&
          !user_memory_copy_to(id, EL0_APP_DATA_VA, &c, sizeof(c)), id,
          "EXITED rejects resume, duplicate completions and controlled copies");
    app_diag_unchanged(id); app_diag_unchanged(1U - id);
    console_printf("  Application termination context %u status %d: %s\n",
        id, (int)status, serviced && valid ? "EXITED" : "FAIL");
  }
  usb_service();
  console_midi_service();
  app_diag_execution_environment();
  return serviced && valid;
}

void application_termination_test(void) {
  if (!el0_diag_idle_ready() || !el0_diag_contexts_empty()) {
    console_puts("Application termination test refused: require idle mappings "
                 "and both contexts EMPTY.\n");
    return;
  }
  app_diag_begin("termination");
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
    app_diag_snapshot();
    app_diag_check(!el0_context_start(0, &invalid), 0,
          "rejected start preserves exited evidence");
    app_diag_unchanged(0); app_diag_unchanged(1);
    // Serial EL0 may overwrite both released pages, but not saved records.
    el0_test_result_t serial;
    app_diag_snapshot();
    bool ran = el0_test_run(&serial);
    el0_context_info_t info;
    exception_frame_t frame;
    app_diag_check(ran && el0_context_get_info(0, &info) &&
          el0_diag_same_context(&info, &app_diag.before[0].info) &&
          el0_context_get_frame(0, &frame) &&
          memcmp(&frame, &app_diag.before[0].frame, sizeof(frame)) == 0 &&
          !user_memory_validate(0, EL0_APP_DATA_VA, 1, USER_MEMORY_READ), 0,
          "serial backing reuse retains signed exit and full frame");
    app_diag_unchanged(1);
    for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
      uint64_t old = app_diag.owned[id];
      app_diag_snapshot();
      bool started = app_diag_remember(id, el0_context_start_application(id));
      app_diag_unchanged(1U - id);
      if (!started)
        goto cleanup;
      app_diag_initialised(id);
      app_diag_check(app_diag.owned[id] > old, id,
          "direct EXITED restart has fresh identity");
      if (!app_diag_reset(id))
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
    if (!app_diag_remember(id, el0_context_start(id, &initial)))
      goto cleanup;
    app_diag_snapshot();
    bool resumed = syscall_resume(id);
    app_diag_unchanged(1U - id);
    exception_frame_t frame;
    el0_context_info_t info;
    app_diag_check(resumed && el0_context_get_info(id, &info) &&
          info.state == EL0_CONTEXT_YIELDED &&
          info.completion_reason == EL0_COMPLETION_NONE &&
          el0_context_get_frame(id, &frame) &&
          frame.x[0] == (uint64_t)(int64_t)SYSCALL_EACCES && !frame.x[1] &&
          !el0_context_syscall_owned(id), id,
          "actual diagnostic EXIT rejects before invalid arguments");
    app_diag_snapshot();
    bool faulted = el0_context_resume(id); // Following diagnostic BRK.
    app_diag_unchanged(1U - id);
    app_diag_check(faulted && el0_context_get_info(id, &info) &&
          info.state == EL0_CONTEXT_FAULTED &&
          info.completion_reason == EL0_COMPLETION_NONE && !info.exit_status,
          id, "owned fault is not normal application completion");
    app_diag_snapshot();
    app_diag_check(!el0_context_start_application(id) &&
        !el0_context_resume(id), id,
          "FAULTED still requires explicit reset");
    app_diag_unchanged(id); app_diag_unchanged(1U - id);
    if (!app_diag_reset(id))
      goto cleanup;
    if (!app_diag_remember(id, el0_context_diag_start(id,
        EL0_CONTEXT_DIAG_NORMAL)))
      goto cleanup;
    bool diagnostic = true;
    for (unsigned int n = 0; n < EL0_CONTEXT_SLICES && diagnostic; n++)
      diagnostic = el0_context_diag_resume(id);
    app_diag_check(diagnostic && el0_context_get_info(id, &info) &&
          info.state == EL0_CONTEXT_EXITED && info.result == 42 &&
          info.completion_reason == EL0_COMPLETION_DIAGNOSTIC, id,
          "diagnostic exit remains distinct");
    if (!app_diag_reset(id))
      goto cleanup;
  }
cleanup:
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    el0_context_info_t info;
    if (app_diag.owned[id] && el0_context_get_info(id, &info) &&
        info.instance == app_diag.owned[id]) {
      if (el0_context_syscall_owned(id))
        app_diag_check(el0_context_syscall_complete(id, SYSCALL_EINVAL, 0), id,
              "release only this test's claim");
      app_diag_reset(id);
    }
  }
  app_diag_execution_environment();
  app_diag_check(el0_diag_contexts_empty(), 0, "final EMPTY slots");
  console_printf("Application termination test: %s (%u checks, %u failures)\n",
      app_diag.failures ? "FAIL" : "PASS", app_diag.checks, app_diag.failures);
}

// Reusable-wrapper acceptance reuses the established snapshots and claims.
static bool runtime_buffers(unsigned int id,
    const struct acceptance_control *c,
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
  app_diag_check(ok, id, "ordinary private reply bytes and both guards");
  bool stack = user_memory_copy_from(id, &buffer, c->stack, sizeof(buffer));
  for (unsigned int i = 0; stack && i < 8; i++)
    stack = buffer.left[i] == 0x5a && buffer.right[i] == 0x5a;
  for (unsigned int i = 0; stack && i < 16; i++)
    stack = buffer.data[i] == (phase >= 4 ? expected[i] : 0x5a);
  app_diag_check(stack, id, "live ordinary stack reply bytes and both guards");
  return ok && stack;
}

static bool runtime_step(unsigned int id, unsigned int phase) {
  app_diag_execution_snapshot(id);
  bool entered = el0_context_resume(id);
  app_diag_execution_preserved(id);
  el0_context_info_t info;
  exception_frame_t pending, after;
  struct acceptance_control c;
  bool observed = el0_context_get_info(id, &info) &&
      el0_context_get_frame(id, &pending) && record(id, &c);
  app_diag_check(entered && observed && info.state == EL0_CONTEXT_SYSCALL &&
        info.workload == EL0_WORKLOAD_APPLICATION &&
            info.instance == app_diag.owned[id] &&
        info.resumptions == phase && !info.yields && !info.result &&
        !info.kernel_failures && info.address_space_ok &&
        info.entered_root == info.address_space_root &&
        info.trapped_root == info.address_space_root &&
        info.restored_root == app_diag.initial_mmu.ttbr0 &&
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
  app_diag_check(c.mode == ACCEPTANCE_WRAPPERS && c.phase == phase &&
      !c.failures &&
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
  app_diag_check(pending.x[8] == operation &&
        memcmp(pending.x, expected, sizeof(expected)) == 0, id,
        "actual wrapper operation, all arguments and empty canonicalisation");
  app_diag_execution_snapshot(id);
  bool serviced = syscall_service(id);
  app_diag_execution_preserved(id);
  observed = el0_context_get_info(id, &info) &&
      el0_context_get_frame(id, &after);
  bool exiting = operation == SYSCALL_EXIT;
  int64_t status = phase == 5 ? SYSCALL_ENOSYS :
      phase == 8 ? SYSCALL_ENOBUFS : SYSCALL_OK;
  uint64_t result = phase == 2 ? id : phase == 3 || phase == 4 ? 16 : 0;
  app_diag_check(serviced && observed && !el0_context_syscall_owned(id) &&
        info.state == (exiting ? EL0_CONTEXT_EXITED : EL0_CONTEXT_YIELDED) &&
        info.completion_reason == (exiting ? EL0_COMPLETION_APPLICATION_EXIT :
            EL0_COMPLETION_NONE) &&
        info.exit_status == (exiting ? exit_status : 0) &&
        info.instance == app_diag.owned[id] && !info.yields && !info.result &&
        !info.kernel_failures && info.address_space_ok, id,
        "production completion, signed EXIT retention and released claim");
  if (!serviced || !observed)
    return false;
  if (!exiting) {
    app_diag_check(after.x[0] == (uint64_t)status && after.x[1] == result, id,
          "returning status/result and error zero result");
    after.x[0] = pending.x[0]; after.x[1] = pending.x[1];
    runtime_buffers(id, &c, phase);
  }
  app_diag_check(memcmp(&after, &pending, sizeof(after)) == 0, id,
        "full saved frame preservation outside returning x0/x1");
  if (exiting) {
    // Fixed trusted oracle, before any reuse. Never broaden EXITED copies.
    memcpy(&c, (const unsigned char *)application_data_backing(id) +
        (APP_ACCEPTANCE_CONTROL - EL0_APP_DATA_VA), sizeof(c));
    app_diag_check(c.phase == ACCEPTANCE_WRAPPER_CALLS && !c.failures &&
          c.verified == 255 && c.context_id == id, id,
          "resumed application verified all wrapper replies before EXIT");
    app_diag_snapshot();
    app_diag_check(!el0_context_resume(id) && !syscall_resume(id) &&
          !syscall_service(id) && !el0_context_syscall_exit(id, 0) &&
          !el0_context_syscall_complete(id, 0, 0) &&
          !user_memory_copy_from(id, &c, APP_ACCEPTANCE_CONTROL, sizeof(c)),
          id, "successful wrapper EXIT cannot resume or regain copy access");
    app_diag_unchanged(id); app_diag_unchanged(1U - id);
    console_printf("  Runtime context %u: EXITED status %d, verified 0xff\n",
                   id, (int)exit_status);
  }
  usb_service();
  console_midi_service();
  app_diag_execution_environment();
  return true;
}

void application_runtime_test(void) {
  if (!el0_diag_idle_ready() || !el0_diag_contexts_empty()) {
    console_puts("Application runtime test refused: require idle mappings "
                 "and both contexts EMPTY.\n");
    return;
  }
  app_diag_begin("runtime");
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
    if (app_diag.owned[id] && el0_context_get_info(id, &info) &&
        info.instance == app_diag.owned[id]) {
      if (el0_context_syscall_owned(id))
        app_diag_check(el0_context_syscall_complete(id, SYSCALL_EINVAL, 0), id,
              "release only this runtime test's claim");
      execution_reset(id);
    }
  }
  app_diag_execution_environment();
  app_diag_check(el0_diag_contexts_empty(), 0,
      "runtime cleanup leaves both slots EMPTY");
  console_printf("Application runtime test: %s (%u checks, %u failures)\n",
                 app_diag.failures ? "FAIL" : "PASS", app_diag.checks,
                     app_diag.failures);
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
