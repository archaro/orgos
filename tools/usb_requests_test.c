#include "process_reference_model.h"
// Production USB request owner, protocol, clients and independent authority.
// Cached topology, contexts, clock and hardware entry points are modeled.
// Including the owner permits exhaustion injection without a firmware hook.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <orgos/usb.h>
#include <orgos/ipc.h>
#include "../src/usb_requests.c"
#include "ipc_internal.h"
#include "observation_wire.h"
#include "syscall_abi.h"
#include "instance_resources.h"
#include "application_authority.h"
#include "system_authority.h"
#include "../userspace/applications/console/usb_request_commands.h"

static el0_context_info_t contexts[PROCESS_CAPACITY];
static int claim = -1;
static unsigned int sender;
static uint64_t clock_us = 100, root = 0x1000;
static bool service = true, topology = true;
static usb_device_t devices[4];
static uint64_t incarnations[4];
static uint32_t epochs[5] = {0, 1, 1, 1, 1};
static unsigned int calls, port_calls[5], active_port;
static bool die_in_owner, transfer_failed, changed, arm_ok = true, begin_ok = true;
static bool life_ok = true, recorded_attempt, enumeration_failed;
static usb_recovery_result_t recovery = USB_RECOVERY_READY;
static unsigned int begins, arms;
static size_t corrupt_offset = SIZE_MAX;
static uint64_t corrupt_value;
static bool lose_reply;

uint64_t timer_now_us(void) { return clock_us++; }
bool el0_context_get_info(unsigned int id, el0_context_info_t *i) {
  if (id >= PROCESS_CAPACITY) return false;
  *i = contexts[id]; return true;
}
bool el0_context_instance_live(unsigned int id, uint64_t instance) {
  return id < PROCESS_CAPACITY && instance && contexts[id].instance == instance &&
      contexts[id].lifetime == EL0_INSTANCE_LIVE && !contexts[id].kernel_failures;
}
bool el0_context_user_memory_ready(unsigned int id) {
  return id < PROCESS_CAPACITY && contexts[id].state != EL0_CONTEXT_EMPTY;
}
bool el0_context_syscall_owned(unsigned int id) { return claim == (int)id; }
bool el0_context_foreground_quiescent(void) { return claim < 0; }
static const mmu_address_space_t idle = {.root_physical=0x1000};
const mmu_address_space_t *mmu_kernel_address_space(void) { return &idle; }
paddr_t mmu_current_root(void) { return root; }
bool mmu_kernel_valid(void) { return true; }
bool usb_service_available(void) { return service; }
bool usb_get_init_info(usb_init_info_t *i) {
  *i = (usb_init_info_t){.result=USB_INIT_OK, .root_port=1,
    .slot_id=1, .address=1}; return topology;
}
bool usb_hub_get_init_info(usb_hub_init_info_t *i) {
  *i = (usb_hub_init_info_t){.result=USB_HUB_INIT_OK, .ports=4}; return topology;
}
uint32_t usb_connection_epoch(uint8_t port) { assert(port < 5); return epochs[port]; }
bool usb_get_device_at(unsigned int i, usb_device_t *d) {
  assert(i < 4); *d = devices[i]; return incarnations[i] != 0;
}
bool usb_managed_record_identity(unsigned int i, uint64_t *inc) {
  assert(i < 4); *inc = incarnations[i]; return *inc != 0;
}
static void owner_enter(uint8_t port) {
  assert(claim < 0 && root == idle.root_physical);
  assert(records[port-1].info.state == IPC_USB_REQUEST_RUNNING);
  assert(records[port-1].info.owner_entered);
  calls++; port_calls[port]++; active_port = port; clock_us += 500;
  if (die_in_owner) {
    die_in_owner = false;
    uint64_t instance = contexts[0].instance;
    contexts[0].lifetime = EL0_INSTANCE_TERMINATED;
    usb_hardware_authority_revoke(0, instance);
    assert(records[port-1].info.state == IPC_USB_REQUEST_RUNNING);
    contexts[0].instance += 2;
    contexts[0].lifetime = EL0_INSTANCE_LIVE;
    contexts[0].state = EL0_CONTEXT_READY;
  }
}
usb_enum_result_t usb_enumerate_port(uint8_t port, usb_enum_info_t *i) {
  owner_enter(port);
  *i = (usb_enum_info_t){.result=enumeration_failed ? USB_ENUM_ADDRESS_FAILED : USB_ENUM_OK,
    .stage=USB_ENUM_STAGE_ADDRESS, .slot_attempted=true, .slot_confirmed=true,
    .prepare_attempted=true, .address_attempted=true, .detail=42};
  if (recorded_attempt) return USB_ENUM_ALREADY_ATTEMPTED;
  unsigned int index = port - 1;
  incarnations[index]++;
  devices[index] = (usb_device_t){.root_port=1, .parent_slot=1,
    .parent_port=port, .generation=100+port};
  return i->result;
}
bool usb_enumeration_recovery_inspect_generation(uint32_t generation,
    usb_recovery_info_t *i) {
  assert(generation);
  owner_enter((uint8_t)(generation-100));
  *i = (usb_recovery_info_t){.result=recovery}; return true;
}
bool usb_enumeration_recovery_begin_generation(uint32_t generation) {
  assert(generation == 100+active_port); begins++; return begin_ok;
}
bool usb_lifecycle_arm_generation(uint32_t generation) {
  assert(generation == 100+active_port); arms++; return arm_ok;
}
usb_hub_result_t usb_hub_port_status(uint8_t port, usb_hub_port_t *i) {
  owner_enter(port);
  *i = (usb_hub_port_t){.port=port, .status=0x101,
    .change=changed, .transfer_result=transfer_failed ? XHCI_CONTROL_TIMEOUT : XHCI_CONTROL_OK,
    .completion_code=transfer_failed ? 0 : 1};
  return transfer_failed ? USB_HUB_TRANSFER_FAILED : USB_HUB_OK;
}
bool usb_lifecycle_port_inspect_generation(uint32_t generation,
    usb_lifecycle_port_info_t *i) {
  owner_enter((uint8_t)(generation-100));
  *i = (usb_lifecycle_port_info_t){.generation=generation, .current_status=0x101,
    .current_change=changed, .last_sequence=(1ULL << 40) + 17, .last_status=0x123,
    .last_change=3}; return life_ok;
}
bool xhci_downstream_connection_ownership(uint8_t r, uint8_t h, uint8_t p,
    xhci_connection_ownership_t *i) {
  assert(r == 1 && h == 1 && p == active_port);
  *i = XHCI_CONNECTION_UNCERTAIN; return true; // Inspection never releases it.
}

static void begin_claim(unsigned int id) {
  assert(claim < 0); claim = id; contexts[id].state = EL0_CONTEXT_SYSCALL;
}
static void end_claim(void) { contexts[claim].state = EL0_CONTEXT_YIELDED; claim = -1; }
orgos_ipc_result_t orgos_ipc_call(uint64_t endpoint, uint64_t operation,
    const void *request, size_t length, void *reply, size_t capacity) {
  assert(endpoint == IPC_ENDPOINT_USB);
  begin_claim(sender);
  unsigned int before = calls;
  unsigned char wire[264];
  assert(capacity <= 256); memset(wire, 0xa5, sizeof(wire));
  ipc_result_t result = ipc_usb_requests(sender, operation, request, length,
      wire+4, capacity);
  assert(result.length <= capacity && (!result.status || !result.length));
  for (size_t k = 0; k < sizeof(wire); k++)
    if (k < 4 || k >= 4+result.length) assert(wire[k] == 0xa5);
  if (result.length) memcpy(reply, wire+4, result.length);
  assert(before == calls); // All public calls are hardware-free.
  end_claim();
  if (corrupt_offset != SIZE_MAX && !result.status) {
    assert(corrupt_offset+8 <= result.length);
    obs_put64((unsigned char *)reply+corrupt_offset, corrupt_value);
  }
  if (lose_reply && !result.status) return (orgos_ipc_result_t){SYSCALL_EFAULT, 0};
  return (orgos_ipc_result_t){result.status, result.length};
}
static orgos_usb_request_target_t target(uint32_t port) {
  orgos_usb_request_target_result_t t = orgos_usb_get_request_target(port);
  assert(!t.call.status && t.result == OBS_PRESENT && t.info.port == port);
  return t.info;
}
static uint64_t submit(uint32_t port, uint32_t op) {
  orgos_usb_request_target_t t = target(port);
  orgos_usb_request_submit_result_t r;
  if (op == IPC_USB_REQUEST_ENUMERATION) r = orgos_usb_request_enumeration(&t);
  else if (op == IPC_USB_REQUEST_RECOVERY) r = orgos_usb_request_recovery(&t);
  else if (op == IPC_USB_REQUEST_HUB) r = orgos_usb_request_hub_refresh(&t);
  else r = orgos_usb_request_lifecycle_refresh(&t);
  assert(!r.call.status && r.admission == IPC_USB_REQUEST_ACCEPTED && r.id);
  return r.id;
}
static orgos_usb_request_info_t inspect(uint32_t port, uint64_t id,
    uint32_t state, uint32_t outcome) {
  orgos_usb_request_info_result_t r = orgos_usb_inspect_request(port, id);
  assert(!r.call.status && r.result == OBS_PRESENT);
  assert(r.info.state == state && r.info.outcome == outcome && r.info.id == id);
  return r.info;
}
static void finish_one(uint32_t port) {
  unsigned int before = calls; assert(usb_requests_step());
  assert(calls == before+1 && active_port == port);
}
static void malformed(void) {
  unsigned char q[40] = {1}, reply[264];
  usb_request_record_t before[4]; memcpy(before, records, sizeof(records));
  uint64_t serial_before = serial;
  begin_claim(0);
  for (uint64_t op = IPC_USB_REQUEST_TARGET; op <= IPC_USB_REQUEST_TIMING; op++) {
    bool submission = op >= IPC_USB_REQUEST_ENUMERATE && op <= IPC_USB_REQUEST_LIFECYCLE_REFRESH;
    size_t n = submission ? 32 : op == IPC_USB_REQUEST_TARGET || op == IPC_USB_REQUEST_DISCOVER ? 8 : 16;
    size_t cap = op == IPC_USB_REQUEST_TARGET ? 56 : submission ? 40 :
      op == IPC_USB_REQUEST_TIMING ? 80 : op == IPC_USB_REQUEST_ACKNOWLEDGE ? 32 : 256;
    memset(q, 0, sizeof(q)); q[0] = 1; q[submission ? 12 : 8] = submission ? 4 : 1;
    memset(reply, 0xa5, sizeof(reply));
    for (size_t k = 0; k <= 33; k++) if (k != n) {
      ipc_result_t r = ipc_usb_requests(0, op, q, k, reply+4, cap);
      assert(r.status == SYSCALL_EINVAL && !r.length);
    }
    assert(ipc_usb_requests(0, op, q, n, reply+4, cap-1).status == SYSCALL_ENOBUFS);
    q[submission ? 24 : 4] = 1;
    assert(ipc_usb_requests(0, op, q, n, reply+4, cap).status == SYSCALL_EINVAL);
    for (size_t k = 0; k < sizeof(reply); k++) assert(reply[k] == 0xa5);
  }
  assert(ipc_usb_requests(0, (1ULL<<32)|IPC_USB_REQUEST_ENUMERATE, q, 32,
      reply, 256).status == SYSCALL_ENOSYS);
  end_claim();
  assert(serial == serial_before && !memcmp(before, records, sizeof(records)));
}
static char output_text[4096];
static size_t output_length;
static bool output_fails;
static bool output(const char *bytes, size_t n) {
  if (output_fails) return false;
  assert(output_length+n < sizeof(output_text));
  memcpy(output_text+output_length, bytes, n);
  output_length += n; output_text[output_length] = 0; return true;
}
static void command(const char *args, console_command_result_t expected) {
  output_length = 0; output_text[0] = 0;
  assert(console_usb_hardware(args, output) == expected);
}
static void presentation(void) {
  uint64_t before = serial;
  const char *invalid[] = {"enumerate port 0", "enumerate port 5",
    "enumerate port 2 junk", "recover 101 junk", "lifecycle port 101 junk",
    "request ack 1 2 junk", "hubports extra"};
  for (unsigned int n = 0; n < sizeof(invalid)/sizeof(invalid[0]); n++) {
    command(invalid[n], COMMAND_CONTINUE); assert(serial == before);
  }
  output_fails = true;
  command("enumerate port 2", COMMAND_OUTPUT_ERROR);
  assert(serial == before+1 && records[1].info.state == IPC_USB_REQUEST_QUEUED);
  output_fails = false; finish_one(2); // Failed printing did not undo adoption.
  enumeration_failed = false;
  command("recover 101", COMMAND_CONTINUE);
  assert(strstr(output_text, "accepted") && records[0].info.state == IPC_USB_REQUEST_QUEUED);
  finish_one(1);
  char args[96];
  snprintf(args, sizeof(args), "request status 1 %llu", (unsigned long long)serial);
  command(args, COMMAND_CONTINUE);
  assert(strstr(output_text, "recovery still continuing"));
  command("lifecycle port 101", COMMAND_CONTINUE);
  assert(strstr(output_text, "accepted")); finish_one(1);
  command("requests", COMMAND_CONTINUE); // Reconciles accepted IDs.
  before = serial;
  command("hubports", COMMAND_CONTINUE);
  assert(serial == before+4 && strstr(output_text, "no atomic hardware snapshot"));
  for (unsigned int n = 0; n < 4; n++) assert(usb_requests_step());
}
int main(void) {
  for (unsigned int i = 0; i < PROCESS_CAPACITY; i++) contexts[i] = (el0_context_info_t){
    .state=EL0_CONTEXT_READY, .workload=EL0_WORKLOAD_APPLICATION,
    .instance=10+i, .lifetime=EL0_INSTANCE_LIVE};
  // Observation permission is independent and cannot submit or ACK.
  assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(0)));
  orgos_usb_request_target_t t = target(1);
  assert(orgos_usb_request_hub_refresh(&t).call.status == SYSCALL_EACCES);
  assert(!serial && !calls);
  application_authority_revoke(APPLICATION_GRANT_OBSERVATION,0, 10);
  assert(application_authority_grant(APPLICATION_GRANT_USB_POLICY,test_reference(0)));
  assert(application_authority_grant(APPLICATION_GRANT_MIDI_POLICY,test_reference(0)));
  assert(system_irq_authority_grant(test_reference(0)));
  assert(system_audit_authority_grant(test_reference(0)));
  assert(system_msi_authority_grant(test_reference(0)));
  assert(orgos_usb_request_hub_refresh(&t).call.status == SYSCALL_EACCES);
  assert(!serial && !calls);
  application_authority_revoke(APPLICATION_GRANT_USB_POLICY,0, 10);
  application_authority_revoke(APPLICATION_GRANT_MIDI_POLICY,0, 10);
  system_authority_revoke(0, 10);
  assert(usb_hardware_authority_grant(test_reference(0)));
  begin_claim(0);
  assert(!application_authority_authorized(APPLICATION_GRANT_USB_POLICY,0) &&
      !application_authority_authorized(APPLICATION_GRANT_MIDI_POLICY,0) &&
      !application_authority_authorized(APPLICATION_GRANT_OBSERVATION,0) &&
      !system_irq_authority_authorized(0) &&
      !system_audit_authority_authorized(0) &&
      !system_msi_authority_authorized(0));
  end_claim();
  assert(!usb_hardware_authority_grant(test_reference(1)));
  assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(1)));
  malformed();
  uint64_t ids[5] = {0};
  for (uint32_t p = 1; p <= 4; p++) ids[p] = submit(p, IPC_USB_REQUEST_HUB);
  t = target(1);
  assert(orgos_usb_request_hub_refresh(&t).admission == IPC_USB_REQUEST_BUSY);
  assert(serial == 4 && !calls);
  assert(orgos_usb_acknowledge_request(1, ids[1]).outcome == IPC_USB_REQUEST_ACK_BUSY);
  begin_claim(0); assert(!usb_requests_step()); end_claim();
  root = 0x2000; assert(!usb_requests_step()); root = 0x1000;
  usb_requests_midi_boundary();
  for (uint32_t p = 1; p <= 4; p++) {
    assert(!usb_requests_dispatch_turn()); // Automatic opportunity.
    assert(usb_requests_dispatch_turn()); // Exactly one port, round robin.
    assert(active_port == p);
    usb_requests_midi_boundary();
    orgos_usb_request_info_t i = inspect(p, ids[p], IPC_USB_REQUEST_COMPLETE,
        IPC_USB_REQUEST_SUCCESS);
    assert(i.progress == IPC_USB_REQUEST_OBSERVATION_VALID && i.observation_us &&
        i.status == 0x101 && i.connection_owner == 3 && i.owner_entered);
    unsigned int before = calls;
    inspect(p, ids[p], IPC_USB_REQUEST_COMPLETE, IPC_USB_REQUEST_SUCCESS);
    assert(calls == before);
  }
  orgos_usb_request_timing_result_t timing = orgos_usb_get_request_timing(1, ids[1]);
  assert(!timing.call.status && timing.info.submission_us &&
      timing.info.admission_delay_us && timing.info.owner_us >= 500 &&
      timing.info.inspected && timing.info.maximum_midi_gap_valid &&
      timing.info.maximum_midi_gap_us >= 500 && timing.info.midi_passes == 5);
  assert(orgos_usb_acknowledge_request(1, ids[1]).outcome == IPC_USB_REQUEST_ACK_NEW);
  assert(orgos_usb_acknowledge_request(1, ids[1]).outcome == IPC_USB_REQUEST_ACK_AGAIN);
  ids[1] = submit(1, IPC_USB_REQUEST_ENUMERATION); finish_one(1);
  orgos_usb_request_info_t i = inspect(1, ids[1], IPC_USB_REQUEST_COMPLETE, IPC_USB_REQUEST_SUCCESS);
  assert(i.observed_generation == 101 && i.progress & IPC_USB_REQUEST_ATTEMPT_RECORDED &&
      i.replacements == 1 && !i.unacknowledged_displacements);
  uint64_t displaced = ids[1];
  recorded_attempt = true;
  ids[1] = submit(1, IPC_USB_REQUEST_ENUMERATION); finish_one(1);
  i = inspect(1, ids[1], IPC_USB_REQUEST_COMPLETE, IPC_USB_REQUEST_RECORDED);
  assert(i.unacknowledged_displacements == 1 && !(i.progress & IPC_USB_REQUEST_ATTEMPT_RECORDED));
  assert(orgos_usb_inspect_request(1, displaced).result == OBS_LOST);
  assert(orgos_usb_acknowledge_request(1, displaced).result == OBS_LOST);
  assert(orgos_usb_inspect_request(1, serial+1).result == OBS_FUTURE);
  // Automatic action/replacement after adoption must never retarget.
  recorded_attempt = false;
  ids[1] = submit(1, IPC_USB_REQUEST_ENUMERATION);
  incarnations[0]++;
  unsigned int before = calls;
  assert(usb_requests_step() && calls == before);
  inspect(1, ids[1], IPC_USB_REQUEST_STALE, IPC_USB_REQUEST_TARGET_CHANGED);
  ids[1] = submit(1, IPC_USB_REQUEST_HUB); epochs[1]++;
  assert(usb_requests_step() && calls == before);
  inspect(1, ids[1], IPC_USB_REQUEST_STALE, IPC_USB_REQUEST_TARGET_CHANGED);
  // Generation-qualified recovery, ineligibility, failed gate, partial arming.
  recovery = USB_RECOVERY_EP0_OUTCOME_UNKNOWN;
  ids[1] = submit(1, IPC_USB_REQUEST_RECOVERY); finish_one(1);
  inspect(1, ids[1], IPC_USB_REQUEST_FAILED, IPC_USB_REQUEST_INELIGIBLE);
  assert(!begins && !arms);
  recovery = USB_RECOVERY_READY; begin_ok = false;
  ids[1] = submit(1, IPC_USB_REQUEST_RECOVERY); finish_one(1);
  inspect(1, ids[1], IPC_USB_REQUEST_FAILED, IPC_USB_REQUEST_GATE_FAILED);
  assert(begins == 1 && !arms);
  begin_ok = true; arm_ok = false;
  ids[1] = submit(1, IPC_USB_REQUEST_RECOVERY); finish_one(1);
  i = inspect(1, ids[1], IPC_USB_REQUEST_FAILED, IPC_USB_REQUEST_GATE_CLOSED_UNARMED);
  assert(i.progress == IPC_USB_REQUEST_GATE_CLOSED && arms == 1);
  arm_ok = true;
  ids[1] = submit(1, IPC_USB_REQUEST_RECOVERY); finish_one(1);
  i = inspect(1, ids[1], IPC_USB_REQUEST_COMPLETE, IPC_USB_REQUEST_LIFECYCLE_ARMED);
  assert(i.progress == (IPC_USB_REQUEST_GATE_CLOSED|IPC_USB_REQUEST_ARMED));
  // Fresh observations are separate from retained cache/notifications.
  ids[1] = submit(1, IPC_USB_REQUEST_LIFECYCLE); finish_one(1);
  i = inspect(1, ids[1], IPC_USB_REQUEST_COMPLETE, IPC_USB_REQUEST_SUCCESS);
  assert(i.notification_sequence == (1ULL << 40) + 17 && i.notification_status == 0x123);
  life_ok = false;
  ids[1] = submit(1, IPC_USB_REQUEST_LIFECYCLE); finish_one(1);
  i = inspect(1, ids[1], IPC_USB_REQUEST_FAILED, IPC_USB_REQUEST_REFRESH_FAILED);
  assert(!i.observation_us && !i.status && !i.progress);
  transfer_failed = true;
  ids[1] = submit(1, IPC_USB_REQUEST_HUB); finish_one(1);
  i = inspect(1, ids[1], IPC_USB_REQUEST_FAILED, IPC_USB_REQUEST_REFRESH_FAILED);
  assert(!i.observation_us && !i.status && i.subsystem_result == 3 && i.detail == (6<<8));
  transfer_failed = false; changed = true;
  ids[1] = submit(1, IPC_USB_REQUEST_HUB); finish_one(1);
  i = inspect(1, ids[1], IPC_USB_REQUEST_STALE, IPC_USB_REQUEST_TARGET_CHANGED);
  assert(!i.observation_us && !i.progress); changed = false;
  enumeration_failed = true;
  ids[1] = submit(1, IPC_USB_REQUEST_ENUMERATION); finish_one(1);
  i = inspect(1, ids[1], IPC_USB_REQUEST_FAILED, IPC_USB_REQUEST_ENUMERATION_FAILED);
  assert(i.subsystem_result == IPC_USB_ENUM_ADDRESS_FAILED && i.detail == 42 &&
      (i.progress & (1U<<7)) && i.observed_incarnation);
  // Lost reply adoption is reconciled by discovery; never retry blindly.
  t = target(1); lose_reply = true;
  assert(orgos_usb_request_hub_refresh(&t).call.status == SYSCALL_EFAULT);
  lose_reply = false;
  orgos_usb_request_info_result_t found = orgos_usb_discover_request(1);
  assert(!found.call.status && found.info.id == serial && found.info.state == IPC_USB_REQUEST_QUEUED);
  ids[1] = found.info.id;
  uint64_t old = contexts[0].instance;
  usb_hardware_authority_revoke(0, old);
  sender = 1;
  i = inspect(1, ids[1], IPC_USB_REQUEST_CANCELLED, IPC_USB_REQUEST_AUTHORITY_LOST);
  assert(!i.owner_entered && i.requester_instance == old);
  assert(orgos_usb_acknowledge_request(1, ids[1]).call.status == SYSCALL_EACCES);
  sender = 0; assert(usb_hardware_authority_grant(test_reference(0)));
  // Synthetic injection inside a synchronous owner is not a Pi interleaving.
  ids[1] = submit(1, IPC_USB_REQUEST_HUB); die_in_owner = true; finish_one(1);
  assert(orgos_usb_inspect_request(1, ids[1]).call.status == SYSCALL_EACCES);
  assert(usb_hardware_authority_grant(test_reference(0)));
  usb_hardware_authority_revoke(0, old); // Cannot revoke replacement grant.
  sender = 1;
  i = inspect(1, ids[1], IPC_USB_REQUEST_COMPLETE, IPC_USB_REQUEST_SUCCESS);
  assert(i.requester_instance == old && i.owner_entered);
  sender = 0;
  assert(orgos_usb_acknowledge_request(1, ids[1]).call.status == SYSCALL_EACCES);
  ids[1] = submit(1, IPC_USB_REQUEST_HUB);
  service = false; usb_requests_maintenance(false);
  sender = 1;
  inspect(1, ids[1], IPC_USB_REQUEST_FAILED, IPC_USB_REQUEST_UNAVAILABLE);
  sender = 0; service = true;
  // Stale mapping readiness revokes queued work only at quiescence, using
  // the original instance even while its lifecycle remains modeled LIVE.
  ids[1] = submit(1, IPC_USB_REQUEST_HUB);
  uint64_t stale_instance = contexts[0].instance;
  contexts[0].state = EL0_CONTEXT_EMPTY;
  claim = 1;
  usb_hardware_authority_step();
  assert(records[0].info.state == IPC_USB_REQUEST_QUEUED);
  claim = -1;
  usb_hardware_authority_step();
  assert(records[0].info.state == IPC_USB_REQUEST_CANCELLED &&
      records[0].info.outcome == IPC_USB_REQUEST_AUTHORITY_LOST &&
      records[0].info.requester_instance == stale_instance &&
      !records[0].info.owner_entered);
  usb_hardware_authority_step(); // Repeated stale cleanup preserves evidence.
  contexts[0].state = EL0_CONTEXT_READY;
  assert(usb_hardware_authority_grant(test_reference(0)));
  // Strict client rejection of malformed fixed replies.
  for (size_t n = 0; n < 5; n++) {
    static const size_t offsets[] = {0, 8+3*8, 8+16*8, 8+20*8, 8+21*8};
    static const uint64_t values[] = {1ULL<<32, 7, 2, 1ULL<<63, 5};
    corrupt_offset = offsets[n]; corrupt_value = values[n];
    assert(orgos_usb_inspect_request(1, ids[1]).call.bad_reply);
  }
  corrupt_offset = 8+5*8; corrupt_value = 2;
  assert(orgos_usb_get_request_target(1).call.bad_reply);
  corrupt_offset = SIZE_MAX;
  presentation();
  unsigned int high=PROCESS_CAPACITY-1U;
  usb_hardware_authority_revoke(0,contexts[0].instance);
  sender=high;assert(usb_hardware_authority_grant(test_reference(high)));
  uint64_t high_request=submit(1,IPC_USB_REQUEST_HUB);finish_one(1);
  orgos_usb_request_info_result_t high_info=orgos_usb_inspect_request(1,high_request);
  assert(!high_info.call.bad_reply && !high_info.call.status &&
      high_info.info.requester_context==high &&
      high_info.info.requester_instance==contexts[high].instance);
  corrupt_offset=8+5*8;corrupt_value=1ULL<<32;
  assert(orgos_usb_inspect_request(1,high_request).call.bad_reply);corrupt_offset=SIZE_MAX;
  usb_hardware_authority_revoke(high,contexts[high].instance);
  sender=0;assert(usb_hardware_authority_grant(test_reference(0)));
  usb_request_record_t saved = records[0];
  uint64_t saved_serial = serial;
  epochs[1] = UINT32_MAX; t = target(1);
  assert(orgos_usb_request_hub_refresh(&t).admission == IPC_USB_REQUEST_EXHAUSTED);
  assert(serial == saved_serial && !memcmp(&saved, &records[0], sizeof(saved)));
  epochs[1] = 7; t = target(1); serial = UINT64_MAX;
  assert(orgos_usb_request_hub_refresh(&t).admission == IPC_USB_REQUEST_EXHAUSTED);
  assert(!memcmp(&saved, &records[0], sizeof(saved)));
  printf("USB requests: PASS (production admission/executor/protocol/client, 4 ports, %u owner calls)\n", calls);
  puts("Clock/hardware/lifetime injection modeled; no target EL0, DMA or latency acceptance claim.");
}
