#include "process_reference_test.h"
#include "process_limits.h"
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
#include "ipc_abi.h"
#include "syscall.h"
#include "syscall_abi.h"
#include "terminal.h"
#include "usb.h"
#include "usb_abi.h"
#include "application_authority.h"
#include "usb_hardware_authority.h"
#include "usb_requests.h"
#include "usb_hub.h"
#include "usb_enumerate.h"
#include "observation_abi.h"
#include "execution_watchdog.h"
#include "system_authority.h"
#include "midi_resources.h"
#include "midi_output.h"
#include "midi_auto.h"
#include "midi_abi.h"
#include "system_abi.h"
#include "kernel_status.h"
#include "gic.h"
#include "kernel_user_code.h"

static uint64_t counter, compare;
static int32_t application_status=-7;
static bool fixed_process_script,fixed_multiprocess_script;
static unsigned int multiprocess_passes;
static uint64_t native_entries;
static unsigned int process_rounds, process_passes;
static void supervisor_tests(void);
extern void native_accounting_expect(uint64_t,uint64_t,uint64_t,uint64_t);
static unsigned int console_peer_passes;
static void execution_evidence_tests(void);
static bool masked, timer_enabled;
static bool observe_irqs, invalid_user_frame, expect_unarmed_irq;
static uint64_t invalid_pc=1, invalid_sp=3;
static uint32_t modeled_irq_source=GIC_IRQ_UART0;
static uint64_t modeled_irqs, inspections;
extern bool native_forbid_live_audit;
static bool forbid_inspection, fail_capture_inspection, inspection_failure;
extern void exception_irq_entry(exception_frame_t *, vaddr_t);
uint64_t execution_timer_frequency(void) { return 1000000; }
uint64_t execution_timer_now(void) { return counter; }
bool execution_timer_init(void) { timer_enabled = false; return true; }
bool execution_timer_irqs_enabled(void) { return !masked; }
void execution_timer_stop(void) { timer_enabled = false; }
void execution_timer_start(uint64_t deadline) {
  compare = deadline; timer_enabled = true;
}
uint64_t execution_timer_control(void) {
  return timer_enabled ? 1U | (counter >= compare ? 4U : 0U) : 2U;
}
uint64_t kernel_irq_lock(void) {
  bool previous = masked;
  masked = true;
  return previous;
}
void kernel_irq_unlock(uint64_t flags) { masked = flags != 0; }

static enum { CALL, EXIT, FAULT, DIAGNOSTIC_EXIT, WATCHDOG, STALE_EVENT,
  LATE_SYNC } trap;
static unsigned int stale_case;
static bool rx_empty, policy_enabled, midi_enabled, msi_enabled;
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

void midi_auto_set_enabled(bool enabled) {midi_enabled=enabled;}
bool midi_auto_get_info(midi_auto_info_t *i) {
  *i=(midi_auto_info_t){.enabled=midi_enabled};return true;
}
bool usb_service_available(void) {return true;}
bool usb_msi_mode_get_info(usb_msi_mode_info_t *i) {
  *i=(usb_msi_mode_info_t){.enabled=msi_enabled};return true;
}
bool usb_msi_mode_set(bool enabled) {msi_enabled=enabled;return true;}


el0_context_trap_t el0_context_classify_svc(el0_workload_t workload,
    const exception_frame_t *frame) {
  (void)frame;
  return workload == EL0_WORKLOAD_DIAGNOSTIC && trap == DIAGNOSTIC_EXIT ?
      EL0_CONTEXT_TRAP_EXIT : EL0_CONTEXT_TRAP_FAULT;
}

extern exception_frame_t *el0_context_enter(exception_frame_t *kernel);
uint64_t el0_context_switch(void) {
  exception_frame_t kernel = {.spsr = 5,.elr=0x410300,.sp=0x183fd0};
  masked = true; // Production assembly saves DAIF then masks before publish.
  exception_frame_t *saved = el0_context_enter(&kernel);
  exception_frame_t frame = *saved;
  native_entries++;
  if (fixed_multiprocess_script) {
    execution_watchdog_info_t armed;execution_watchdog_read(&armed);
    const user_space_t *space=el0_context_slot_space(armed.execution.context_id);
    const application_t *application=application_image_owner(space->image);
    trap=frame.elr==0x90004 ? FAULT : frame.elr==0x90000 ? WATCHDOG :
        application->selector==APPLICATION_CONSOLE ? CALL :
        armed.execution.entry>=4 ? EXIT : CALL;
  }
  if (fixed_process_script) {
    execution_watchdog_info_t armed;execution_watchdog_read(&armed);
    trap=frame.elr==0x90004 ? FAULT :
        armed.execution.entry>=3 ? EXIT : CALL;
  }
  if (observe_irqs && trap!=WATCHDOG) {
    frame.vector=9;
    if (invalid_user_frame) {
      frame.elr=invalid_pc;frame.sp=invalid_sp;frame.sp_el0=invalid_sp;
    }
    modeled_irq_source=GIC_IRQ_UART0;
    exception_frame_t original=frame;
    uint64_t before=inspections;
    exception_irq_entry(&frame,0x410008);
    assert(!memcmp(&frame,&original,sizeof(frame)));
    if (expect_unarmed_irq) assert(inspections==before);
  }
  if (trap == WATCHDOG || trap == STALE_EVENT) {
    execution_watchdog_info_t armed;
    execution_watchdog_read(&armed);
    assert(armed.execution.armed && timer_enabled);
    frame.vector = 9;
    frame.esr = 0xbaad; // IRQ syndrome is intentionally not a sync fault.
    frame.far = 0x12345678;
    for (unsigned int n = 0; n < 31; n++)
      frame.x[n] = 0x4100 + n;
    frame.spsr |= 0x60000000;
    trapped = frame;
    exception_frame_t expected;
    counter = compare - 1;
    execution_watchdog_irq(&frame); // Old pending token in a fresh entry.
    assert(timer_enabled && !el0_context_handle_interrupt(&frame, &expected));
    assert(!memcmp(&trapped, &frame, sizeof(frame)));
    if (trap == STALE_EVENT) {
      execution_watchdog_leave(armed.execution.context_id,
          armed.execution.instance, armed.execution.entry);
      assert(execution_watchdog_arm(stale_case == 0 ?
          1U - armed.execution.context_id : armed.execution.context_id,
          armed.execution.instance + (stale_case == 1),
          armed.execution.entry + (stale_case == 2)));
    }
    counter = compare;
    bool redirected;
    if (observe_irqs && trap==WATCHDOG) {
      modeled_irq_source=GIC_IRQ_EXECUTION_TIMER;
      exception_irq_entry(&frame,0x410008);
      expected=kernel;
      redirected=!memcmp(&frame,&kernel,sizeof(frame));
    } else {
      execution_watchdog_irq(&frame);
      redirected=el0_context_handle_interrupt(&frame,&expected);
    }
    assert(!timer_enabled);
    if (trap == WATCHDOG) {
      assert(redirected && !memcmp(&frame, &expected, sizeof(frame)));
      assert(!memcmp(&frame, &kernel, sizeof(frame)));
      assert(!el0_context_handle_interrupt(&frame, &expected));
      masked = false;
      return switch_failures;
    }
    assert(!redirected && !memcmp(&frame, &trapped, sizeof(frame)));
    // A mismatched event cannot redirect/terminate the actual active owner.
    // Let this modeled workload return normally through SVC instead.
    frame = *saved;
  }
  frame.vector = 8;
  frame.esr = trap == FAULT ? (0x24ULL << 26) | (1U << 25) | 4U :
      (0x15ULL << 26) | (1U << 25) | SYSCALL_SVC;
  if (trap == DIAGNOSTIC_EXIT)
    frame.esr = 0;
  frame.far = trap == FAULT ? 0xdeadbeef : 0;
  frame.x[8] = trap == EXIT ? SYSCALL_EXIT : SYSCALL_NOP;
  for (unsigned int n = 0; n < 6; n++)
    frame.x[n] = 0;
  if (fixed_multiprocess_script && trap==CALL) {
    execution_watchdog_info_t armed;execution_watchdog_read(&armed);
    const user_space_t *space=el0_context_slot_space(armed.execution.context_id);
    if (application_image_owner(space->image)->selector==APPLICATION_DIAGNOSTIC) {
      if (armed.execution.entry==1) frame.x[8]=SYSCALL_GET_CONTEXT_ID;
      if (armed.execution.entry==2) {
        frame.x[8]=SYSCALL_IPC_CALL;
        frame.x[0]=IPC_ENDPOINT_ECHO;frame.x[1]=IPC_ECHO;
        frame.x[2]=space->image->constants.start;frame.x[3]=sizeof("OrgOS");
        frame.x[4]=space->image->writable.start;frame.x[5]=sizeof("OrgOS");
      }
    }
  }
  if (trap == EXIT)
    frame.x[0] = (uint64_t)(int64_t)application_status;
  if (invalid_user_frame) {
    frame.elr=invalid_pc;frame.sp=invalid_sp;frame.sp_el0=invalid_sp;
  }
  trapped = frame;
  if (trap == LATE_SYNC)
    counter = compare; // Synchronous selection/disarm wins a pending expiry.
  inspection_failure=fail_capture_inspection;
  assert(el0_context_handle_exception(&frame));
  inspection_failure=false;
  assert(!timer_enabled);
  assert(!memcmp(&frame, &kernel, sizeof(frame)));
  masked = false;
  return switch_failures;
}

// The test uses real EXIT dispatch and the real USB handler under a genuine
// production claim, but does not route IPC transport or execute user code.
#ifndef MULTIPROCESS_CAPACITY_TEST
bool ipc_call(unsigned int caller, const uint64_t arguments[6],
    ipc_result_t *result) {
  (void)caller; (void)arguments; (void)result;
  abort();
}

#endif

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
    memcpy(data[id], el0_context_slot_space(id)->writable.alias,
        sizeof(data[id]));
    memcpy(stack[id], el0_context_slot_space(id)->stack.alias,
        sizeof(stack[id]));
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
    assert(!memcmp(data[id], el0_context_slot_space(id)->writable.alias,
        sizeof(data[id])));
    assert(!memcmp(stack[id], el0_context_slot_space(id)->stack.alias,
        sizeof(stack[id])));
  }
}

static void claim(unsigned int id) {
  trap = CALL;
  assert(el0_context_resume(test_reference(id)));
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

// Cached target shims; no hardware owner is entered by this lifetime fixture.
bool usb_get_init_info(usb_init_info_t *i) {
  *i = (usb_init_info_t){.result=USB_INIT_OK, .root_port=1,
    .slot_id=1, .address=1}; return true;
}
bool usb_hub_get_init_info(usb_hub_init_info_t *i) {
  *i = (usb_hub_init_info_t){.result=USB_HUB_INIT_OK, .ports=4}; return true;
}
uint32_t usb_connection_epoch(uint8_t port) { assert(port <= 4); return 7; }
#ifndef MIDI_NATIVE_LIFETIME
bool usb_get_device_at(unsigned int index, usb_device_t *device) {
  (void)index; (void)device; return false;
}
bool usb_managed_record_identity(unsigned int index, uint64_t *incarnation) {
  (void)index; (void)incarnation; return false;
}

#endif

// Controlled native close edge for the production resource table/barriers.
// No firmware hook; the separate owner fixture exercises actual MIDI handles.
static bool midi_close_blocked;
#ifndef MIDI_NATIVE_LIFETIME
static bool midi_close_failed;
#endif
#ifndef MIDI_NATIVE_LIFETIME
static unsigned int definition_retains;
bool midi_port_definition_retain(unsigned int id,uint32_t serial) {
  assert(id==1 && serial==42);definition_retains++;return true;
}
bool midi_port_definition_release(unsigned int id,uint32_t serial) {
  assert(id==1 && serial==42 && definition_retains);
  definition_retains--;return true;
}
midi_status_t midi_port_get_info(unsigned int id, midi_port_info_t *i) {
  *i=(midi_port_info_t){.id=id, .definition_serial=42, .generation=55,
    .state=MIDI_PORT_BOUND, .key={.root_port=1, .hub_port=1,
      .direction=MIDI_PORT_OUT}};
  return id == 1 ? MIDI_STATUS_OK : MIDI_STATUS_NOT_DEFINED;
}
midi_status_t midi_port_open(unsigned int id, midi_port_handle_t *h) {
  assert(id == 1 && !h->active);
  *h=(midi_port_handle_t){.active=true, .port=1, .definition_serial=42,
    .generation=55, .open_token=1, .direction=MIDI_PORT_OUT};
  return MIDI_STATUS_OK;
}
midi_status_t midi_port_close(midi_port_handle_t *h) {
  assert(h->active);
  if (midi_close_failed) return MIDI_STATUS_FAILED;
  if (midi_close_blocked) return MIDI_STATUS_BUSY;
  h->active=false; return MIDI_STATUS_OK;
}
bool midi_output_get_info(uint32_t g, midi_output_info_t *i) {
  (void)g; (void)i; return false;
}
midi_status_t midi_port_sysex_get_info(const midi_port_sysex_t *s,
    midi_port_sysex_info_t *i) {
  (void)s;(void)i;assert(!"unexpected session in resource-only fixture");
  return MIDI_STATUS_FAILED;
}
midi_status_t midi_port_sysex_cancel(midi_port_sysex_t *s) {
  (void)s;assert(!"unexpected session in resource-only fixture");return MIDI_STATUS_FAILED;
}
midi_status_t midi_port_sysex_end(midi_port_sysex_t *s) {
  (void)s;assert(!"unexpected session in resource-only fixture");return MIDI_STATUS_FAILED;
}



#else
void midi_native_lifetime_prepare(void);
void midi_native_lifetime_progress(void);
void midi_native_lifetime_check(void);
void midi_native_advance_time(void) {counter+=100000;}
#endif

static void terminated_case(unsigned int mode) {
  assert((el0_context_create_application(0,test_application(), NULL) == PROCESS_OK));
  assert((el0_context_create_application(1,test_application(), NULL) == PROCESS_OK));
#ifdef MIDI_NATIVE_LIFETIME
  midi_native_lifetime_prepare();
#endif
  uint64_t old = info(0).instance;
  process_ref_t independent = {0};
  assert(instance_authority_bind(&independent, test_reference(0)));
  assert(instance_authority_live(&independent, 0));
  assert(!instance_authority_live(&independent, 1));
  assert(!instance_authority_bind(&independent, test_reference(1)));
  assert(application_authority_grant(APPLICATION_GRANT_USB_POLICY,test_reference(0)));
  assert(usb_hardware_authority_grant(test_reference(0)));
  assert(terminal_request_grant(test_reference(0)));
  assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(0)));
  assert(application_authority_grant(APPLICATION_GRANT_MIDI_POLICY,test_reference(0)));
  assert(application_authority_grant(APPLICATION_GRANT_MIDI_PROVISION,test_reference(0)));
  assert(system_msi_authority_grant(test_reference(0)));
  assert(system_irq_authority_grant(test_reference(0)));
  assert(system_audit_authority_grant(test_reference(0)));
  rx_empty = false;
  unsigned int attempts = discard_attempts;
  el0_context_reclaim_step();
  assert(discard_attempts == attempts + 1);
  assert(terminal_get_info().state == TERMINAL_GRANT_PENDING);
  snapshot();
  assert(!(el0_context_destroy(test_reference(0)) == PROCESS_OK)); // No implicit death on rejected live reset.
  assert(!(el0_context_create_application(0,test_application(), NULL) == PROCESS_OK));
  unchanged();
  assert(instance_authority_live(&independent, 0));
  rx_empty = true;
  el0_context_reclaim_step();
  assert(terminal_get_info().state == TERMINAL_APPLICATION);
  claim(1);
  assert(!application_authority_authorized(APPLICATION_GRANT_USB_POLICY,1));
  assert(!usb_hardware_authority_authorized(1));
  assert(!application_authority_authorized(APPLICATION_GRANT_OBSERVATION,1));
  assert(!application_authority_authorized(APPLICATION_GRANT_MIDI_POLICY,1));
  assert(!system_msi_authority_authorized(1));
  assert(!system_irq_authority_authorized(1));
  assert(!system_audit_authority_authorized(1));
  assert(!terminal_syscall_authorized(1));
  policy(1, true, SYSCALL_EACCES);
  assert(el0_context_syscall_complete(1, 0, 0));
  claim(0);
  assert(application_authority_authorized(APPLICATION_GRANT_USB_POLICY,0));
  assert(usb_hardware_authority_authorized(0));
  assert(application_authority_authorized(APPLICATION_GRANT_OBSERVATION,0));
  assert(application_authority_authorized(APPLICATION_GRANT_MIDI_POLICY,0));
  assert(application_authority_authorized(APPLICATION_GRANT_MIDI_PROVISION,0));
  assert(system_msi_authority_authorized(0));
  assert(system_irq_authority_authorized(0));
  assert(system_audit_authority_authorized(0));
  assert(terminal_syscall_authorized(0));
  usb_request_target_t target;
  assert(usb_requests_target(1, &target));
  usb_request_adoption_t request = usb_requests_submit(0,
      IPC_USB_REQUEST_HUB, &target);
  assert(request.admission == IPC_USB_REQUEST_ACCEPTED && request.id);
  assert(usb_requests_pending());
  midi_resource_result_t midi_resource;
  midi_port_info_t definition;
  assert(midi_port_get_info(1,&definition) == MIDI_STATUS_OK);
  assert(midi_resources_open(0,1,definition.definition_serial,definition.generation,&midi_resource) == IPC_MIDI_OK);
#ifdef MIDI_NATIVE_LIFETIME
  bool midi_denied;uint64_t session,duration;size_t accepted;
  midi_public_session_t session_info;bool valid;
  assert(midi_sessions_begin(0,midi_resource.id,&session,&duration,&midi_denied) == IPC_MIDI_OK);
  unsigned char payload[191]={0};
  assert(midi_sessions_payload(0,session,payload,sizeof(payload),&accepted,
      &session_info,&midi_denied,&valid) == IPC_MIDI_OK && accepted == sizeof(payload));
#endif
  assert(midi_resource.id);
  midi_close_blocked=true;
  policy(0, mode != 1, SYSCALL_OK);
  unsigned char configuration[8] = {mode != 1}, reply[88];
  ipc_result_t midi = ipc_midi_policy(0, IPC_MIDI_SET_AUTO_ENABLED,
      configuration, sizeof(configuration), reply, sizeof(reply));
  assert(midi.status == SYSCALL_OK && midi.length == IPC_MIDI_SET_AUTO_ENABLED_SIZE);
  ipc_result_t msi = ipc_system_msi_policy(0, configuration,
      sizeof(configuration), reply, sizeof(reply));
  assert(msi.status == SYSCALL_OK && msi.length == IPC_SYSTEM_SET_MSI_MODE_SIZE);
  bool persistent = policy_enabled;
  assert(midi_enabled == persistent && msi_enabled == persistent);
  attempts = discard_attempts;
  el0_context_reclaim_step();
  assert(discard_attempts == attempts); // No cleanup while claimed.
  assert(!el0_context_terminate((process_ref_t){0, old}));
  assert(!(el0_context_destroy(test_reference(1)) == PROCESS_OK));
  assert(el0_context_syscall_complete(0, 0, 0));
  assert(!el0_context_terminate((process_ref_t){1, old}));
  assert(!el0_context_terminate((process_ref_t){0, old + 1}));
  rx_empty = false;
  snapshot();
  if (mode == 0) {
    trap = EXIT;
    assert(syscall_resume(test_reference(0))); // Real EXIT validation and claim completion.
    assert(info(0).completion_reason == EL0_COMPLETION_APPLICATION_EXIT);
    assert(info(0).exit_status == -7);
  } else if (mode == 1) {
    trap = FAULT;
    assert(el0_context_resume(test_reference(0)));
    el0_context_fault_t fault;
    assert(el0_context_get_fault(test_reference(0), &fault));
    assert(fault.far_valid && !memcmp(&fault.frame, &trapped, sizeof(trapped)));
    assert(info(0).state == EL0_CONTEXT_FAULTED);
  } else if (mode == 2) {
    assert(el0_context_terminate((process_ref_t){0, old}));
    assert(info(0).termination == EL0_TERMINATION_TRUSTED);
  } else {
    trap = WATCHDOG;
    assert(el0_context_resume(test_reference(0)));
    el0_context_timeout_t timeout;
    assert(el0_context_get_timeout(test_reference(0), &timeout));
    assert(info(0).termination == EL0_TERMINATION_EXECUTION_TIMEOUT);
    assert(timeout.execution.context_id == 0 &&
        timeout.execution.instance == old &&
        timeout.execution.entry == info(0).resumptions);
    assert(!memcmp(&timeout.interrupted, &trapped, sizeof(trapped)));
    assert(timeout.execution.irq_at >= timeout.execution.deadline);
    assert(timeout.continued_at >= timeout.execution.irq_at);
    el0_context_fault_t fault;
    assert(!el0_context_get_fault(test_reference(0), &fault));
  }
  el0_context_info_t peer = info(1);
  exception_frame_t peer_frame;
  assert(el0_context_get_frame(1, &peer_frame));
  assert(!memcmp(&peer, &evidence[1], sizeof(peer)));
  assert(!memcmp(&peer_frame, &frames[1], sizeof(peer_frame)));
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    assert(!memcmp(data[id], el0_context_slot_space(id)->writable.alias,
        sizeof(data[id])));
    assert(!memcmp(stack[id], el0_context_slot_space(id)->stack.alias,
        sizeof(stack[id])));
  }
  assert(info(0).lifetime == EL0_INSTANCE_TERMINATED);
  assert(!usb_requests_pending()); // Real EXIT/fault/watchdog/trusted revocation.
  assert(info(0).reclamation == INSTANCE_RECLAIM_PENDING);
  assert(discard_attempts == attempts); // Termination performs no UART work.
  assert(terminal_get_info().state == TERMINAL_RECLAIM_PENDING);
  assert(terminal_get_info().state != TERMINAL_KERNEL);
  assert(!application_authority_authorized(APPLICATION_GRANT_USB_POLICY,0));
  assert(!usb_hardware_authority_authorized(0));
  assert(!terminal_syscall_authorized(0));
  assert(!application_authority_authorized(APPLICATION_GRANT_OBSERVATION,0));
  assert(!application_authority_authorized(APPLICATION_GRANT_MIDI_POLICY,0));
  assert(!application_authority_authorized(APPLICATION_GRANT_MIDI_PROVISION,0));
  assert(!system_msi_authority_authorized(0));
  assert(!system_irq_authority_authorized(0));
  assert(!system_audit_authority_authorized(0));
  assert(!application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(0)));
  assert(!application_authority_grant(APPLICATION_GRANT_MIDI_POLICY,test_reference(0)));
  assert(!system_msi_authority_grant(test_reference(0)));
  assert(!instance_authority_live(&independent, 0));
  assert(!application_authority_grant(APPLICATION_GRANT_USB_POLICY,test_reference(0)));
  process_ref_t denied = {0};
  assert(!instance_authority_bind(&denied, test_reference(0)));
  assert(!denied.instance);
  assert((info(0).state!=EL0_CONTEXT_EMPTY)); // Retained allocator backing cannot be released.
  memset(el0_context_slot_space(0)->writable.alias, 0x71, EL0_APP_DATA_BYTES);
  snapshot();
  for (unsigned int n = 0; n < 3; n++) {
    assert(!(el0_context_destroy(test_reference(0)) == PROCESS_OK));
    assert(!(el0_context_create_application(0,test_application(), NULL) == PROCESS_OK));
    exception_frame_t diagnostic = {.elr = 0x90000, .sp = EL0_STACK_TOP,
      .sp_el0 = EL0_STACK_TOP};
    assert(!(el0_context_create_diagnostic(0,test_application(), &diagnostic, NULL) == PROCESS_OK));
    assert(el0_context_terminate((process_ref_t){0, old})); // Idempotent, no evidence change.
    el0_context_reclaim_step();
    assert(discard_attempts == attempts + n + 1);
    unchanged();
    assert(policy_enabled == persistent);
    assert(midi_enabled == persistent && msi_enabled == persistent);
    assert(terminal_get_info().instance == old);
  }
  rx_empty = true;
  el0_context_reclaim_step();
  // Terminal handover alone is insufficient: a real native release refusal
  // in the production table must gate both authoritative admission paths.
  assert(terminal_get_info().state == TERMINAL_KERNEL);
  assert(info(0).reclamation == INSTANCE_RECLAIM_PENDING);
  assert(midi_resources_status(0,old) == INSTANCE_RECLAIM_PENDING);
#ifndef MIDI_NATIVE_LIFETIME
  midi_close_failed=true;
  el0_context_reclaim_step();
  assert(info(0).reclamation == INSTANCE_RECLAIM_BLOCKED);
  assert(midi_resources_status(0,old) == INSTANCE_RECLAIM_BLOCKED);
  snapshot();
  assert(el0_context_associated((process_ref_t){0,old}));
  assert(!(el0_context_destroy((process_ref_t){0,old}) == PROCESS_OK));
  assert(!(el0_context_create_application(0,test_application(), NULL) == PROCESS_OK));
  unchanged();
  midi_close_failed=false;
#endif
#ifdef MIDI_NATIVE_LIFETIME
  midi_cleanup_info_t cleanup;
  assert(midi_resources_cleanup_info(0,old,&cleanup));
  assert(cleanup.resources==1 && cleanup.sessions==1 &&
      cleanup.phase==1 && cleanup.result==IPC_MIDI_QUEUE_FULL);
#endif
  snapshot();
  assert(!(el0_context_destroy(test_reference(0)) == PROCESS_OK) &&
      !(el0_context_create_application(0,test_application(), NULL) == PROCESS_OK));
  unchanged();
  midi_close_blocked=false;
#ifdef MIDI_NATIVE_LIFETIME
  midi_native_lifetime_progress();
#endif
  el0_context_reclaim_step();
  assert(midi_resources_status(0,old) == INSTANCE_RECLAIM_COMPLETE);
#ifdef MIDI_NATIVE_LIFETIME
  midi_native_lifetime_check();
#endif
  assert(info(0).reclamation == INSTANCE_RECLAIM_COMPLETE);
  assert(terminal_get_info().state == TERMINAL_KERNEL);
  snapshot();
  attempts = discard_attempts;
  el0_context_reclaim_step();
  el0_context_reclaim_step();
  assert(discard_attempts == attempts);
  unchanged();
  assert(el0_context_create_application(0,test_application(),NULL)==PROCESS_REJECTED);
  assert(el0_context_destroy(test_reference(0))==PROCESS_OK);
  assert((el0_context_create_application(0,test_application(), NULL) == PROCESS_OK));
  uint64_t fresh = info(0).instance;
  assert(fresh > old);
  claim(0);
  assert(!application_authority_authorized(APPLICATION_GRANT_USB_POLICY,0));
  assert(!usb_hardware_authority_authorized(0));
  assert(!application_authority_authorized(APPLICATION_GRANT_OBSERVATION,0));
  assert(!application_authority_authorized(APPLICATION_GRANT_MIDI_POLICY,0));
  assert(!application_authority_authorized(APPLICATION_GRANT_MIDI_PROVISION,0));
  assert(!system_msi_authority_authorized(0));
  assert(!system_irq_authority_authorized(0));
  assert(!system_audit_authority_authorized(0));
  policy(0, !persistent, SYSCALL_EACCES);
  assert(policy_enabled == persistent);
  assert(midi_enabled == persistent && msi_enabled == persistent);
  assert(el0_context_syscall_complete(0, 0, 0));
  assert(application_authority_grant(APPLICATION_GRANT_USB_POLICY,test_reference(0)));
  assert(usb_hardware_authority_grant(test_reference(0)));
  application_authority_revoke(APPLICATION_GRANT_USB_POLICY,0, old);
  usb_hardware_authority_revoke(0, old);
  assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(0)));
  assert(application_authority_grant(APPLICATION_GRANT_MIDI_POLICY,test_reference(0)));
  assert(application_authority_grant(APPLICATION_GRANT_MIDI_PROVISION,test_reference(0)));
  assert(system_msi_authority_grant(test_reference(0)));
  assert(system_irq_authority_grant(test_reference(0)));
  assert(system_audit_authority_grant(test_reference(0)));
  application_authority_revoke(APPLICATION_GRANT_OBSERVATION,0, old);
  application_authority_revoke(APPLICATION_GRANT_MIDI_POLICY,0, old);
  application_authority_revoke(APPLICATION_GRANT_MIDI_PROVISION,0, old);
  system_authority_revoke(0, old);
  terminal_instance_revoke(0, old);
  claim(0);
  assert(application_authority_authorized(APPLICATION_GRANT_USB_POLICY,0));
  assert(usb_hardware_authority_authorized(0));
  assert(application_authority_authorized(APPLICATION_GRANT_OBSERVATION,0));
  assert(application_authority_authorized(APPLICATION_GRANT_MIDI_POLICY,0));
  assert(application_authority_authorized(APPLICATION_GRANT_MIDI_PROVISION,0));
  assert(system_msi_authority_authorized(0));
  assert(system_irq_authority_authorized(0));
  assert(system_audit_authority_authorized(0));
  assert(el0_context_syscall_complete(0, 0, 0));
  // Replacement may inspect as an administrator, never impersonate old owner.
  claim(0);
  usb_request_info_t cancelled;
  assert(usb_requests_inspect(0, 1, request.id, false, &cancelled) == OBS_PRESENT);
  assert(cancelled.state == IPC_USB_REQUEST_CANCELLED &&
      cancelled.requester_instance == old && !cancelled.owner_entered);
  usb_request_ack_t acknowledgement;
  assert(usb_requests_acknowledge(0, 1, request.id, &acknowledgement) == OBS_STALE);
  assert(el0_context_syscall_complete(0, 0, 0));
  // Successful live reset revokes permission; it does not roll back policy.
  assert(native_retire(test_reference(0)));
  assert(native_retire(test_reference(1)));
  assert(policy_enabled == persistent);
  assert(midi_enabled == persistent && msi_enabled == persistent);
  assert((el0_context_create_application(0,test_application(), NULL) == PROCESS_OK));
  claim(0);
  assert(!application_authority_authorized(APPLICATION_GRANT_USB_POLICY,0));
  assert(!usb_hardware_authority_authorized(0));
  assert(el0_context_syscall_complete(0, 0, 0));
  assert(native_retire(test_reference(0)));
}

static void pending_grant_case(void) {
  assert((el0_context_create_application(0,test_application(), NULL) == PROCESS_OK));
  uint64_t instance = info(0).instance;
  assert(application_authority_grant(APPLICATION_GRANT_USB_POLICY,test_reference(0)));
  assert(terminal_request_grant(test_reference(0)));
  rx_empty = false;
  unsigned int attempts = discard_attempts;
  assert(el0_context_terminate((process_ref_t){0, instance}));
  assert(discard_attempts == attempts);
  assert(terminal_get_info().state == TERMINAL_RECLAIM_PENDING);
  assert(!(el0_context_destroy(test_reference(0)) == PROCESS_OK));
  assert(!(el0_context_create_application(0,test_application(), NULL) == PROCESS_OK));
  el0_context_reclaim_step();
  assert(info(0).reclamation == INSTANCE_RECLAIM_PENDING);
  rx_empty = true;
  el0_context_reclaim_step();
  assert(terminal_get_info().state == TERMINAL_KERNEL);
  assert(native_retire(test_reference(0)));

  assert((el0_context_create_application(0,test_application(), NULL) == PROCESS_OK));
  assert(application_authority_grant(APPLICATION_GRANT_USB_POLICY,test_reference(0)));
  assert(terminal_request_grant(test_reference(0)));
  el0_context_reclaim_step();
  assert(terminal_get_info().state == TERMINAL_APPLICATION);
  // Terminal revocation alone is independent of the USB domain grant.
  terminal_instance_revoke(terminal_get_info().context_id,
      terminal_get_info().instance);
  claim(0);
  assert(application_authority_authorized(APPLICATION_GRANT_USB_POLICY,0));
  assert(!terminal_syscall_authorized(0));
  assert(el0_context_syscall_complete(0, 0, 0));
  assert(!(el0_context_destroy(test_reference(0)) == PROCESS_OK));
  el0_context_reclaim_step();
  assert(native_retire(test_reference(0)));
}

static void rejected_reference(process_ref_t reference) {
  process_ref_t output = {17, 19};
  assert(!el0_context_associated(reference));
  assert(!el0_context_live(reference));
  assert(!el0_context_resume(reference));
  assert(!syscall_resume(reference));
  assert(!syscall_service(reference));
  assert(!(el0_context_destroy(reference) == PROCESS_OK));
  assert(!el0_context_terminate(reference));
  assert(!(el0_context_create_application((reference).slot,test_application(), &output) == PROCESS_OK));
  assert(output.slot == 17 && output.instance == 19);
  el0_context_fault_t fault;
  el0_context_timeout_t timeout;
  assert(!el0_context_get_fault(reference, &fault));
  assert(!el0_context_get_timeout(reference, &timeout));
  bool (*const grants[])(process_ref_t) = {
    usb_hardware_authority_grant, system_irq_authority_grant,
    system_audit_authority_grant, system_msi_authority_grant,
    terminal_request_grant
  };
  for (unsigned int i = 0; i < sizeof(grants) / sizeof(grants[0]); i++)
    assert(!grants[i](reference));
  for (unsigned int i=0;i<APPLICATION_GRANT_COUNT;i++)
    assert(!application_authority_grant(i,reference));
  // An invalid candidate cannot even reconcile an unrelated stale grant.
  process_ref_t owner = {1, UINT64_MAX};
  process_ref_t before = owner;
  assert(!instance_authority_grant(&owner, reference));
  assert(!memcmp(&owner, &before, sizeof(owner)));
  unchanged();
}

static void exact_reference_tests(void) {
  process_ref_t first, peer, current, observed;
  assert(el0_context_empty(0) && el0_context_empty(1));
  assert(!el0_context_empty(EL0_CONTEXT_COUNT));
  assert(!el0_context_reference(0, &observed) && !observed.instance);
  assert(!el0_context_reference(UINT32_MAX, &observed));
  assert(!el0_context_reference(0, NULL));
  assert((el0_context_create_application(0,test_application(), &first) == PROCESS_OK));
  assert((el0_context_create_application(1,test_application(), &peer) == PROCESS_OK));
  assert(first.slot == 0 && first.instance && peer.instance ==
      first.instance+1);
  assert(el0_context_reference(0, &observed));
  assert(observed.slot == first.slot && observed.instance == first.instance);
  assert(el0_context_associated(first) && el0_context_live(first));
  assert(native_retire(first));
  assert(!el0_context_associated(first));
  assert(!(el0_context_destroy(first) == PROCESS_OK)); // An empty slot is not the old process.
  assert((el0_context_create_application(0,test_application(), &current) == PROCESS_OK));
  assert(current.instance == peer.instance+1);
  assert(application_authority_grant(APPLICATION_GRANT_USB_POLICY,current));
  assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,current));
  assert(application_authority_grant(APPLICATION_GRANT_MIDI_POLICY,current));
  assert(system_irq_authority_grant(current));
  assert(system_audit_authority_grant(current));
  assert(system_msi_authority_grant(current));
  snapshot();
  rejected_reference(first);
  rejected_reference((process_ref_t){0, 0});
  rejected_reference((process_ref_t){0, peer.instance});
  rejected_reference((process_ref_t){EL0_CONTEXT_COUNT, current.instance});
  rejected_reference((process_ref_t){UINT32_MAX, current.instance});
  claim(0);
  assert(application_authority_authorized(APPLICATION_GRANT_USB_POLICY,0));
  assert(application_authority_authorized(APPLICATION_GRANT_OBSERVATION,0));
  assert(application_authority_authorized(APPLICATION_GRANT_MIDI_POLICY,0));
  assert(system_irq_authority_authorized(0));
  assert(system_audit_authority_authorized(0));
  assert(system_msi_authority_authorized(0));
  snapshot();
  assert(!(el0_context_destroy(current) == PROCESS_OK) && !(el0_context_destroy(peer) == PROCESS_OK));
  assert(!el0_context_resume(peer) && !syscall_service(peer));
  assert(!el0_context_terminate(current));
  assert(!terminal_request_grant(peer));
  unchanged();
  assert(el0_context_syscall_complete(0, 0, 0));
  assert(el0_context_terminate(current));
  assert(el0_context_associated(current) && !el0_context_live(current));
  assert(el0_context_terminate(current)); // Exact retained termination is idempotent.
  snapshot();
  rejected_reference(first);
  rejected_reference((process_ref_t){0, 0});
  process_ref_t replacement;
  assert(el0_context_destroy(current)==PROCESS_OK);
  assert((el0_context_create_application((current).slot,test_application(), &replacement) == PROCESS_OK));
  assert(replacement.instance == current.instance+1);
  assert(el0_context_associated(peer));
  assert(native_retire(replacement) && native_retire(peer));
  puts("Exact process references: stale/peer/zero/claims/replacement/atomicity PASS");
}

#ifdef PROCESS_RELEASE_FAILURE_TEST
static void generalized_process_release_failure(void);
#endif
#ifdef MULTIPROCESS_CAPACITY_TEST
static void multiprocess_capacity_tests(void);
#endif
#ifdef PROCESS_CREATION_QUARANTINE_TEST
static void generalized_creation_quarantine(void);
#endif
void instance_lifetime_test(void) {
#ifdef PROCESS_CREATION_QUARANTINE_TEST
  generalized_creation_quarantine();return;
#endif
#ifdef MULTIPROCESS_CAPACITY_TEST
  multiprocess_capacity_tests(); return;
#endif
#ifdef PROCESS_RELEASE_FAILURE_TEST
  generalized_process_release_failure(); return;
#endif
#ifdef RUNTIME_FACTORY_TEST
  extern void native_factory_registry_init(void);
  native_factory_registry_init();
#endif
  assert(execution_watchdog_init());
  exact_reference_tests();
  assert((el0_context_create_application(0,test_application(), NULL) == PROCESS_OK));
  assert((el0_context_create_application(1,test_application(), NULL) == PROCESS_OK));
  assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(0)));
  assert(application_authority_grant(APPLICATION_GRANT_MIDI_POLICY,test_reference(0)));
  assert(system_msi_authority_grant(test_reference(0)));
  assert(system_irq_authority_grant(test_reference(0)));
  assert(system_audit_authority_grant(test_reference(0)));
  claim(0);
  assert(application_authority_authorized(APPLICATION_GRANT_OBSERVATION,0));
  assert(application_authority_authorized(APPLICATION_GRANT_MIDI_POLICY,0));
  assert(system_msi_authority_authorized(0));
  assert(system_irq_authority_authorized(0));
  assert(system_audit_authority_authorized(0));
  assert(!application_authority_authorized(APPLICATION_GRANT_USB_POLICY,0));
  assert(el0_context_syscall_complete(0, 0, 0));
  assert(application_authority_grant(APPLICATION_GRANT_USB_POLICY,test_reference(1)));
  claim(1);
  assert(application_authority_authorized(APPLICATION_GRANT_USB_POLICY,1));
  assert(!application_authority_authorized(APPLICATION_GRANT_OBSERVATION,1));
  assert(!application_authority_authorized(APPLICATION_GRANT_MIDI_POLICY,1));
  assert(!system_msi_authority_authorized(1));
  assert(!system_irq_authority_authorized(1));
  assert(!system_audit_authority_authorized(1));
  assert(el0_context_syscall_complete(1, 0, 0));
  assert(native_retire(test_reference(0)) &&
      native_retire(test_reference(1)));
  for (unsigned int mode = 0; mode < 4; mode++)
    terminated_case(mode);
  pending_grant_case();
  // Diagnostic exit/fault and live reset retain their existing contracts.
  exception_frame_t initial = {.elr = 0x90000, .sp = EL0_STACK_TOP,
    .sp_el0 = EL0_STACK_TOP};
  assert((el0_context_create_diagnostic(0,test_application(), &initial, NULL) == PROCESS_OK));
  assert(!application_authority_grant(APPLICATION_GRANT_USB_POLICY,test_reference(0)));
  trap = DIAGNOSTIC_EXIT;
  assert(el0_context_resume(test_reference(0)));
  assert(info(0).completion_reason == EL0_COMPLETION_DIAGNOSTIC);
  assert(info(0).reclamation == INSTANCE_RECLAIM_COMPLETE);
  assert(el0_context_destroy(test_reference(0))==PROCESS_OK);
  assert((el0_context_create_diagnostic(0,test_application(), &initial, NULL) == PROCESS_OK));
  trap = FAULT;
  assert(el0_context_resume(test_reference(0)));
  assert(info(0).state == EL0_CONTEXT_FAULTED);
  assert(native_retire(test_reference(0)));
  assert((el0_context_create_application(0,test_application(), NULL) == PROCESS_OK));
  assert(application_authority_grant(APPLICATION_GRANT_USB_POLICY,test_reference(0)));
  trap = CALL;
  switch_failures = 1;
  assert(el0_context_resume(test_reference(0)));
  assert(info(0).lifetime == EL0_INSTANCE_TERMINATED);
  assert(info(0).termination == EL0_TERMINATION_TRUSTED);
  assert(!application_authority_authorized(APPLICATION_GRANT_USB_POLICY,0));
  assert(native_retire(test_reference(0)));
  switch_failures = 0;
  assert((el0_context_create_application(0,test_application(), NULL) == PROCESS_OK));
  // A pending expiry at EL1 cannot redirect a continuation or kill a slot.
  exception_frame_t el1 = {.vector = 5, .spsr = 5, .elr = 0x1234};
  exception_frame_t original = el1, expected;
  uint64_t flags = kernel_irq_lock();
  assert(execution_watchdog_arm(0, info(0).instance, 1));
  counter = compare;
  execution_watchdog_irq(&el1);
  assert(!el0_context_handle_interrupt(&el1, &expected));
  assert(!memcmp(&el1, &original, sizeof(el1)));
  kernel_irq_unlock(flags);
  assert(info(0).lifetime == EL0_INSTANCE_LIVE);
  for (stale_case = 0; stale_case < 3; stale_case++) {
    trap = STALE_EVENT;
    assert(el0_context_resume(test_reference(0)));
    assert(info(0).lifetime == EL0_INSTANCE_LIVE &&
        info(0).state == EL0_CONTEXT_SYSCALL);
    assert(syscall_service(test_reference(0)));
  }
  trap = LATE_SYNC;
  assert(syscall_resume(test_reference(0)));
  assert(info(0).lifetime == EL0_INSTANCE_LIVE);
  // Same-instance re-entry after stale delivery receives a new deadline.
  trap = CALL;
  assert(syscall_resume(test_reference(0)));
  assert(info(0).lifetime == EL0_INSTANCE_LIVE);
  el0_context_info_t before_masked = info(0);
  masked = true;
  assert(!el0_context_resume(test_reference(0)));
  el0_context_info_t after_masked = info(0);
  assert(!memcmp(&before_masked, &after_masked, sizeof(before_masked)));
  uint64_t saved_counter = counter;
  counter = UINT64_MAX - 1;
  assert(!execution_watchdog_arm(0, before_masked.instance, 1));
  assert(!timer_enabled);
  counter = saved_counter;
  masked = false;
  assert(native_retire(test_reference(0)));
  puts("Instance lifetime: exit/fault/authority/pending barriers/reuse PASS");
  puts("Execution watchdog: modeled IRQ races/timeout/continuation/lifetime PASS");
  supervisor_tests();
  execution_evidence_tests();
#ifdef RUNTIME_FACTORY_TEST
  extern void runtime_factory_tests(void);
  runtime_factory_tests();
#endif
#ifndef RUNTIME_FACTORY_TEST
  extern void process_identity_exhaustion_test(void);
  process_identity_exhaustion_test();
#endif
}

uint64_t timer_now_us(void) {return counter;}

#include "console_supervisor_test.inc"

#include "execution_evidence_test.inc"

#ifdef RUNTIME_FACTORY_TEST
#include "runtime_space_factory_test.inc"
#endif

#ifdef MULTIPROCESS_CAPACITY_TEST
#include "multiprocess_capacity_test.inc"
#endif

#if defined(MULTIPROCESS_CAPACITY_TEST) || defined(PROCESS_RELEASE_FAILURE_TEST) || defined(PROCESS_CREATION_QUARANTINE_TEST)
#include "el0_context_diag.h"
// Verdict policy is unselected here; lifetime and ownership remain actual.
bool el0_context_diag_get_info(unsigned int slot,el0_context_diag_info_t *out) {
  *out=(el0_context_diag_info_t){0};
  return el0_context_get_info(slot,&out->execution);
}
#endif
