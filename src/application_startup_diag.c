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

#if APPLICATION_STARTUP_DIAGNOSTICS
#include "ipc_abi.h"

// No application-specific metadata or writable workload protocol is needed.
// Eight EL0 returns per run bound steps, not time spent before a trap.
enum { STARTUP_STEPS = 8 };
// Observed public buffer addresses only; no application metadata/control ABI.
static struct { vaddr_t constants, data, stack; } startup_buffers[2];

static bool startup_step(unsigned int id, unsigned int step) {
  if (step < 1 || step > STARTUP_STEPS)
    return false;
  app_diag_execution_snapshot(id);
  bool entered = el0_context_resume(id);
  app_diag_execution_preserved(id);
  el0_context_info_t info;
  exception_frame_t pending, after;
  bool observed = el0_context_get_info(id, &info) &&
      el0_context_get_frame(id, &pending);
  bool valid = entered && observed && info.state == EL0_CONTEXT_SYSCALL &&
      info.workload == EL0_WORKLOAD_APPLICATION &&
          info.instance == app_diag.owned[id] &&
      info.resumptions == step && !info.yields && !info.result &&
      !info.kernel_failures && info.address_space_ok &&
      info.entered_root == info.address_space_root &&
      info.trapped_root == info.address_space_root &&
      info.restored_root == app_diag.initial_mmu.ttbr0 &&
      pending.vector == 8 && pending.esr == 0x56000000 &&
      (pending.spsr & 0x1fU) == 0 &&
      (pending.spsr & 0x3c0U) == info.expected_daif &&
      pending.sp == pending.sp_el0 && !(pending.sp & 15U) &&
      pending.sp >= application_image.stack.start &&
      pending.sp < application_image.stack.end &&
      pending.elr >= application_image.text.start + 4 &&
      pending.elr < application_image.text.end && !(pending.elr & 3U);
  app_diag_check(valid, id,
      "startup SVC frame, instance, bounded step, stack and roots");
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
      app_diag_check(valid, id,
          "immutable request and unaligned private reply");
      if (!valid)
        return false;
      startup_buffers[id].constants = request;
      startup_buffers[id].data = reply;
      if (startup_buffers[1U - id].data)
        app_diag_check(startup_buffers[1U - id].data == reply &&
              startup_buffers[1U - id].constants == request, id,
              "same buffer VAs across independent application backings");
      arguments[2] = request;
      arguments[4] = reply;
    } else if (step == 5) {
      vaddr_t reply = pending.x[4];
      valid = reply >= pending.sp &&
          reply <= application_image.stack.end - 16 &&
          (reply & 7U) == 3 &&
          user_memory_validate(id, reply, 16, USER_MEMORY_WRITE);
      app_diag_check(valid, id, "ordinary unaligned live stack reply");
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
  app_diag_check(valid, id,
      "actual runtime SVC and expected operation/arguments");
  if (!valid)
    return false;
  app_diag_execution_snapshot(id);
  bool serviced = syscall_service(id);
  app_diag_execution_preserved(id);
  valid = serviced && el0_context_get_info(id, &info) &&
      el0_context_get_frame(id, &after) && !el0_context_syscall_owned(id) &&
      info.state == (exiting ? EL0_CONTEXT_EXITED : EL0_CONTEXT_YIELDED) &&
      info.completion_reason == (exiting ? EL0_COMPLETION_APPLICATION_EXIT :
          EL0_COMPLETION_NONE) && info.exit_status == (exiting ? status : 0) &&
      info.instance == app_diag.owned[id] && info.resumptions == step &&
      !info.yields && !info.result && !info.kernel_failures &&
      info.address_space_ok;
  app_diag_check(valid, id,
      "production completion, exact signed status and claim release");
  if (!valid)
    return false;
  if (!exiting) {
    int64_t expected_status = step == 6 ? SYSCALL_ENOSYS : SYSCALL_OK;
    uint64_t expected_result = step == 2 ? id : step == 4 ||
        step == 5 ? 16 : 0;
    app_diag_check(after.x[0] == (uint64_t)expected_status &&
          after.x[1] == expected_result, id,
          "returning NOP/ID/echo/error/empty results");
    after.x[0] = pending.x[0]; after.x[1] = pending.x[1];
  }
  app_diag_check(memcmp(&after, &pending, sizeof(after)) == 0, id,
        "saved frame retained outside returning x0/x1");
  if (exiting) {
    unsigned char byte;
    app_diag_snapshot();
    app_diag_check(!el0_context_resume(id) && !syscall_resume(id) &&
          !syscall_service(id) && !el0_context_owns_stack(id) &&
          !user_memory_copy_from(id, &byte, application_image.writable.start,
              1),
          id, "EXITED rejects resumption/service and controlled reads");
    app_diag_unchanged(id); app_diag_unchanged(1U - id);
    console_printf("  Startup context %u: EXITED status %d (%s)\n", id,
        (int)status, id ? "explicit exit" : "main return");
  }
  usb_service();
  console_midi_service();
  app_diag_execution_environment();
  return true;
}

void application_startup_test(void) {
  if (!el0_diag_idle_ready() || !el0_diag_contexts_empty()) {
    console_puts("Application startup test refused: require idle mappings "
                 "and both contexts EMPTY.\n");
    return;
  }
  app_diag_begin("startup");
  memset(startup_buffers, 0, sizeof(startup_buffers));
  if (!app_diag_start(0) || !app_diag_start(1))
    goto cleanup;
  el0_context_info_t first, second;
  app_diag_check(el0_context_get_info(0, &first) &&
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
  uint64_t previous = app_diag.owned[0];
  if (!app_diag_start(0)) // Direct EXITED restart, peer remains YIELDED.
    goto cleanup;
  app_diag_check(app_diag.owned[0] > previous, 0,
      "direct EXITED restart has fresh identity");
  for (unsigned int step = 1; step <= STARTUP_STEPS; step++)
    if (!startup_step(0, step))
      goto cleanup;
  if (!startup_step(1, STARTUP_STEPS))
    goto cleanup;
cleanup:
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    el0_context_info_t info;
    if (app_diag.owned[id] && el0_context_get_info(id, &info) &&
        info.instance == app_diag.owned[id]) {
      if (el0_context_syscall_owned(id))
        app_diag_check(el0_context_syscall_complete(id, SYSCALL_EINVAL, 0), id,
              "release only this startup test's claim");
      app_diag_execution_snapshot(id);
      app_diag_reset(id);
      app_diag_execution_preserved(id);
    }
  }
  app_diag_execution_environment();
  app_diag_check(el0_diag_contexts_empty(), 0,
      "startup cleanup leaves both slots EMPTY");
  console_printf("Application startup test: %s (%u checks, %u failures)\n",
                 app_diag.failures ? "FAIL" : "PASS", app_diag.checks,
                     app_diag.failures);
}
#else
void application_startup_test(void) {
  console_puts("Application startup: UNAVAILABLE (runtime_test contract).\n");
}
#endif
