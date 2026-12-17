// Production context, authority, resource and terminal mechanisms with only
// execution/root/UART observations modeled. Never linked into firmware.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "el0_context.h"
#include "el0_context_policy.h"
#include "application_image.h"
#include "instance_authority.h"
#include "ipc_internal.h"
#include "syscall.h"
#include "syscall_abi.h"
#include "terminal.h"
#include "usb.h"
#include "usb_abi.h"
#include "usb_policy_authority.h"

static enum { CALL, EXIT, FAULT, DIAGNOSTIC_EXIT } trap;
static bool rx_empty, policy_enabled;
static unsigned int discard_attempts;
static uint64_t switch_failures;
static exception_frame_t trapped;
static el0_context_info_t evidence[EL0_CONTEXT_COUNT];
static exception_frame_t frames[EL0_CONTEXT_COUNT];
static terminal_info_t terminal_evidence;
static unsigned char data[EL0_CONTEXT_COUNT][EL0_APP_DATA_BYTES];
static unsigned char stack[EL0_CONTEXT_COUNT][EL0_STACK_BYTES];

bool uart_rx_discard_pending(void) {
  discard_attempts++;
  return rx_empty;
}

void usb_auto_enum_set_enabled(bool enabled) { policy_enabled = enabled; }
bool usb_auto_enum_get_info(usb_auto_enum_info_t *info) {
  *info = (usb_auto_enum_info_t){.enabled = policy_enabled};
  return true;
}

bool el0_stack_probe(paddr_t backing, paddr_t peer, el0_stack_probe_t *probe) {
  assert(backing != peer);
  *probe = (el0_stack_probe_t){backing, backing, true, true};
  return true;
}

el0_context_trap_t el0_context_classify_svc(el0_workload_t workload,
    const exception_frame_t *frame) {
  (void)frame;
  return workload == EL0_WORKLOAD_DIAGNOSTIC && trap == DIAGNOSTIC_EXIT ?
      EL0_CONTEXT_TRAP_EXIT : EL0_CONTEXT_TRAP_FAULT;
}

extern exception_frame_t *el0_context_enter(exception_frame_t *kernel);
uint64_t el0_context_switch(void) {
  exception_frame_t kernel = {.spsr = 5};
  exception_frame_t *saved = el0_context_enter(&kernel);
  exception_frame_t frame = *saved;
  frame.vector = 8;
  frame.esr = trap == FAULT ? (0x24ULL << 26) | (1U << 25) | 4U :
      (0x15ULL << 26) | (1U << 25) | SYSCALL_SVC;
  if (trap == DIAGNOSTIC_EXIT)
    frame.esr = 0;
  frame.far = trap == FAULT ? 0xdeadbeef : 0;
  frame.x[8] = trap == EXIT ? SYSCALL_EXIT : SYSCALL_NOP;
  for (unsigned int n = 0; n < 6; n++)
    frame.x[n] = 0;
  if (trap == EXIT)
    frame.x[0] = (uint64_t)(int64_t)-7;
  trapped = frame;
  assert(el0_context_handle_exception(&frame));
  assert(!memcmp(&frame, &kernel, sizeof(frame)));
  return switch_failures;
}

// The test uses real EXIT dispatch and the real USB handler under a genuine
// production claim, but does not route IPC transport or execute user code.
bool ipc_call(unsigned int caller, const uint64_t arguments[6],
    ipc_result_t *result) {
  (void)caller; (void)arguments; (void)result;
  abort();
}

void exception_panic(uint64_t vector, uint64_t esr, uint64_t elr,
    uint64_t far, uint64_t spsr) {
  (void)vector; (void)esr; (void)elr; (void)far; (void)spsr;
  abort();
}

static el0_context_info_t info(unsigned int id) {
  el0_context_info_t result;
  assert(el0_context_get_info(id, &result));
  return result;
}

static void snapshot(void) {
  terminal_evidence = terminal_get_info();
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    evidence[id] = info(id);
    assert(el0_context_get_frame(id, &frames[id]));
    memcpy(data[id], application_data_backing(id), sizeof(data[id]));
    memcpy(stack[id], el0_stack_backing(id), sizeof(stack[id]));
  }
}

static void unchanged(void) {
  terminal_info_t owner = terminal_get_info();
  assert(owner.state == terminal_evidence.state &&
      owner.context_id == terminal_evidence.context_id &&
      owner.instance == terminal_evidence.instance &&
      owner.transitions == terminal_evidence.transitions);
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    el0_context_info_t now = info(id);
    exception_frame_t frame;
    assert(el0_context_get_frame(id, &frame));
    assert(!memcmp(&now, &evidence[id], sizeof(now)));
    assert(!memcmp(&frame, &frames[id], sizeof(frame)));
    assert(!memcmp(data[id], application_data_backing(id), sizeof(data[id])));
    assert(!memcmp(stack[id], el0_stack_backing(id), sizeof(stack[id])));
  }
}

static void claim(unsigned int id) {
  trap = CALL;
  assert(el0_context_resume(id));
  el0_syscall_request_t call;
  assert(el0_context_syscall_begin(id, &call));
  assert(call.operation == SYSCALL_NOP);
}

static void policy(unsigned int id, bool enabled, int64_t expected) {
  unsigned char request = enabled;
  ipc_result_t result = ipc_usb(id, IPC_USB_SET_AUTO_ENABLED,
      &request, 1, NULL, 0);
  assert(result.status == expected && !result.length);
}

static void terminated_case(unsigned int mode) {
  assert(el0_context_start_application(0));
  assert(el0_context_start_application(1));
  uint64_t old = info(0).instance;
  instance_authority_t independent = {0};
  assert(instance_authority_bind(&independent, 0));
  assert(instance_authority_live(&independent, 0));
  assert(!instance_authority_live(&independent, 1));
  assert(!instance_authority_bind(&independent, 1));
  assert(usb_policy_authority_grant(0));
  assert(terminal_request_grant(0));
  rx_empty = false;
  unsigned int attempts = discard_attempts;
  el0_context_reclaim_step();
  assert(discard_attempts == attempts + 1);
  assert(terminal_get_info().state == TERMINAL_GRANT_PENDING);
  snapshot();
  assert(!el0_context_reset(0)); // No implicit death on rejected live reset.
  assert(!el0_context_start_application(0));
  unchanged();
  assert(instance_authority_live(&independent, 0));
  rx_empty = true;
  el0_context_reclaim_step();
  assert(terminal_get_info().state == TERMINAL_APPLICATION);
  claim(1);
  assert(!usb_policy_authority_authorized(1));
  assert(!terminal_syscall_authorized(1));
  policy(1, true, SYSCALL_EACCES);
  assert(el0_context_syscall_complete(1, 0, 0));
  claim(0);
  assert(usb_policy_authority_authorized(0));
  assert(terminal_syscall_authorized(0));
  policy(0, mode != 1, SYSCALL_OK);
  bool persistent = policy_enabled;
  attempts = discard_attempts;
  el0_context_reclaim_step();
  assert(discard_attempts == attempts); // No cleanup while claimed.
  assert(!el0_context_terminate(0, old));
  assert(!el0_context_reset(1));
  assert(el0_context_syscall_complete(0, 0, 0));
  assert(!el0_context_terminate(1, old));
  assert(!el0_context_terminate(0, old + 1));
  rx_empty = false;
  snapshot();
  if (mode == 0) {
    trap = EXIT;
    assert(syscall_resume(0)); // Real EXIT validation and claim completion.
    assert(info(0).completion_reason == EL0_COMPLETION_APPLICATION_EXIT);
    assert(info(0).exit_status == -7);
  } else if (mode == 1) {
    trap = FAULT;
    assert(el0_context_resume(0));
    el0_context_fault_t fault;
    assert(el0_context_get_fault(0, &fault));
    assert(fault.far_valid && !memcmp(&fault.frame, &trapped, sizeof(trapped)));
    assert(info(0).state == EL0_CONTEXT_FAULTED);
  } else {
    assert(el0_context_terminate(0, old));
    assert(info(0).termination == EL0_TERMINATION_TRUSTED);
  }
  el0_context_info_t peer = info(1);
  exception_frame_t peer_frame;
  assert(el0_context_get_frame(1, &peer_frame));
  assert(!memcmp(&peer, &evidence[1], sizeof(peer)));
  assert(!memcmp(&peer_frame, &frames[1], sizeof(peer_frame)));
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    assert(!memcmp(data[id], application_data_backing(id), sizeof(data[id])));
    assert(!memcmp(stack[id], el0_stack_backing(id), sizeof(stack[id])));
  }
  assert(info(0).lifetime == EL0_INSTANCE_TERMINATED);
  assert(info(0).reclamation == INSTANCE_RECLAIM_PENDING);
  assert(discard_attempts == attempts); // Termination performs no UART work.
  assert(terminal_get_info().state == TERMINAL_RECLAIM_PENDING);
  assert(!terminal_kernel_input_allowed());
  assert(!usb_policy_authority_authorized(0));
  assert(!terminal_syscall_authorized(0));
  assert(!instance_authority_live(&independent, 0));
  assert(!usb_policy_authority_grant(0));
  instance_authority_t denied = {0};
  assert(!instance_authority_bind(&denied, 0));
  assert(!denied.instance);
  assert(el0_context_owns_stack(0)); // Serial el0 cannot scrub these bytes.
  memset(application_data_backing(0), 0x71, EL0_APP_DATA_BYTES);
  snapshot();
  for (unsigned int n = 0; n < 3; n++) {
    assert(!el0_context_reset(0));
    assert(!el0_context_start_application(0));
    exception_frame_t diagnostic = {.elr = 0x90000, .sp = EL0_STACK_TOP,
      .sp_el0 = EL0_STACK_TOP};
    assert(!el0_context_start(0, &diagnostic));
    assert(el0_context_terminate(0, old)); // Idempotent, no evidence change.
    el0_context_reclaim_step();
    assert(discard_attempts == attempts + n + 1);
    unchanged();
    assert(policy_enabled == persistent);
    assert(terminal_get_info().instance == old);
  }
  rx_empty = true;
  el0_context_reclaim_step();
  assert(info(0).reclamation == INSTANCE_RECLAIM_COMPLETE);
  assert(terminal_kernel_input_allowed());
  snapshot();
  attempts = discard_attempts;
  el0_context_reclaim_step();
  el0_context_reclaim_step();
  assert(discard_attempts == attempts);
  unchanged();
  if (mode == 1) {
    assert(!el0_context_start_application(0)); // Fault still requires reset.
    assert(el0_context_reset(0));
  }
  assert(el0_context_start_application(0));
  uint64_t fresh = info(0).instance;
  assert(fresh > old);
  claim(0);
  assert(!usb_policy_authority_authorized(0));
  policy(0, !persistent, SYSCALL_EACCES);
  assert(policy_enabled == persistent);
  assert(el0_context_syscall_complete(0, 0, 0));
  assert(usb_policy_authority_grant(0));
  usb_policy_authority_revoke(0, old);
  terminal_instance_revoke(0, old);
  claim(0);
  assert(usb_policy_authority_authorized(0));
  assert(el0_context_syscall_complete(0, 0, 0));
  // Successful live reset revokes permission; it does not roll back policy.
  assert(el0_context_reset(0));
  assert(el0_context_reset(1));
  assert(policy_enabled == persistent);
  assert(el0_context_start_application(0));
  claim(0);
  assert(!usb_policy_authority_authorized(0));
  assert(el0_context_syscall_complete(0, 0, 0));
  assert(el0_context_reset(0));
}

static void pending_grant_case(void) {
  assert(el0_context_start_application(0));
  uint64_t instance = info(0).instance;
  assert(usb_policy_authority_grant(0));
  assert(terminal_request_grant(0));
  rx_empty = false;
  unsigned int attempts = discard_attempts;
  assert(el0_context_terminate(0, instance));
  assert(discard_attempts == attempts);
  assert(terminal_get_info().state == TERMINAL_RECLAIM_PENDING);
  assert(!el0_context_reset(0));
  assert(!el0_context_start_application(0));
  el0_context_reclaim_step();
  assert(info(0).reclamation == INSTANCE_RECLAIM_PENDING);
  rx_empty = true;
  el0_context_reclaim_step();
  assert(terminal_kernel_input_allowed());
  assert(el0_context_reset(0));

  assert(el0_context_start_application(0));
  assert(usb_policy_authority_grant(0));
  assert(terminal_request_grant(0));
  el0_context_reclaim_step();
  assert(terminal_get_info().state == TERMINAL_APPLICATION);
  // Terminal revocation alone is independent of the USB domain grant.
  terminal_revoke();
  claim(0);
  assert(usb_policy_authority_authorized(0));
  assert(!terminal_syscall_authorized(0));
  assert(el0_context_syscall_complete(0, 0, 0));
  assert(!el0_context_reset(0));
  el0_context_reclaim_step();
  assert(el0_context_reset(0));
}

void instance_lifetime_test(void) {
  for (unsigned int mode = 0; mode < 3; mode++)
    terminated_case(mode);
  pending_grant_case();
  // Diagnostic exit/fault and live reset retain their existing contracts.
  exception_frame_t initial = {.elr = 0x90000, .sp = EL0_STACK_TOP,
    .sp_el0 = EL0_STACK_TOP};
  assert(el0_context_start(0, &initial));
  assert(!usb_policy_authority_grant(0));
  trap = DIAGNOSTIC_EXIT;
  assert(el0_context_resume(0));
  assert(info(0).completion_reason == EL0_COMPLETION_DIAGNOSTIC);
  assert(info(0).reclamation == INSTANCE_RECLAIM_COMPLETE);
  assert(el0_context_start(0, &initial));
  trap = FAULT;
  assert(el0_context_resume(0));
  assert(info(0).state == EL0_CONTEXT_FAULTED);
  assert(el0_context_reset(0));
  assert(el0_context_start_application(0));
  assert(usb_policy_authority_grant(0));
  trap = CALL;
  switch_failures = 1;
  assert(el0_context_resume(0));
  assert(info(0).lifetime == EL0_INSTANCE_TERMINATED);
  assert(info(0).termination == EL0_TERMINATION_TRUSTED);
  assert(!usb_policy_authority_authorized(0));
  assert(el0_context_reset(0));
  puts("Instance lifetime: exit/fault/authority/pending barriers/reuse PASS");
}
