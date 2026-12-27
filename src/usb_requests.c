#include "usb_requests.h"
#include "usb_hardware_authority.h"
#include "application_authority.h"
#include "el0_context.h"
#include "usb.h"
#include "usb_hub.h"
#include "xhci.h"
#include "usb_enumerate.h"
#include "timer.h"
#include "mmu.h"
#include "observation_abi.h"
#include "string.h"

_Static_assert(USB_REQUEST_CAPACITY == USB_MANAGED_DEVICE_CAPACITY &&
    USB_REQUEST_CAPACITY == USB_HUB_PORTS, "USB request topology");

typedef struct {
  usb_request_info_t info;
  uint8_t root_port, hub_slot;
  uint64_t submission_us, owner_us, first_inspected_us;
  bool inspected;
} usb_request_record_t;
static usb_request_record_t records[USB_REQUEST_CAPACITY];
static uint64_t serial, midi_boundary, maximum_midi_gap, midi_passes;
static bool midi_boundary_valid, midi_gap_valid;
static unsigned int cursor;

static bool terminal(const usb_request_record_t *r) {
  return r->info.state >= IPC_USB_REQUEST_COMPLETE;
}
static void finish(usb_request_record_t *r, uint32_t state, uint32_t outcome) {
  r->info.state = state;
  r->info.outcome = outcome;
  r->info.finished_us = timer_now_us();
}
static bool target_snapshot(uint32_t port, usb_request_target_t *target,
    usb_init_info_t *root) {
  *target = (usb_request_target_t){0};
  usb_hub_init_info_t hub;
  if (!port || port > USB_REQUEST_CAPACITY || !usb_get_init_info(root) ||
      root->result != USB_INIT_OK || !root->root_port || !root->slot_id ||
      !root->address || !usb_hub_get_init_info(&hub) ||
      hub.result != USB_HUB_INIT_OK || !hub.ports ||
      hub.ports > USB_HUB_PORTS || port > hub.ports)
    return false;
  *target = (usb_request_target_t){.port=port,
    .epoch=usb_connection_epoch((uint8_t)port), .index=USB_MANAGED_DEVICE_CAPACITY,
    .available=usb_service_available()};
  bool found = false;
  for (unsigned int i = 0; i < USB_MANAGED_DEVICE_CAPACITY; i++) {
    usb_device_t device;
    if (!usb_get_device_at(i, &device) || device.root_port != root->root_port ||
        device.parent_slot != root->slot_id || device.parent_port != port)
      continue;
    if (found || !usb_managed_record_identity(i, &target->incarnation))
      return false; // Ambiguity is not an empty connection.
    found = true;
    target->index = i;
    target->generation = device.generation;
  }
  return true;
}
bool usb_requests_target(uint32_t port, usb_request_target_t *target) {
  usb_init_info_t root;
  return target && target_snapshot(port, target, &root);
}
static bool matches(const usb_request_target_t *a, const usb_request_target_t *b) {
  return a->port == b->port && a->epoch == b->epoch && a->index == b->index &&
      a->incarnation == b->incarnation && a->generation == b->generation;
}
static bool current_target(const usb_request_record_t *r,
    usb_request_target_t *now, bool complete_identity) {
  usb_init_info_t root;
  if (!target_snapshot((uint32_t)r->info.port, now, &root) ||
      root.root_port != r->root_port || root.slot_id != r->hub_slot ||
      now->epoch != r->info.expected_epoch || now->epoch == UINT32_MAX)
    return false;
  return !complete_identity || (now->index == r->info.expected_index &&
      now->incarnation == r->info.expected_incarnation &&
      now->generation == r->info.expected_generation);
}
usb_request_adoption_t usb_requests_submit(unsigned int sender,
    uint32_t operation, const usb_request_target_t *target) {
  usb_request_adoption_t result = {.admission=IPC_USB_REQUEST_REJECTED, .reason=1};
  el0_context_info_t caller;
  if (!usb_hardware_authority_authorized(sender) ||
      !el0_context_get_info(sender, &caller))
    return result;
  if (!target || !target->port || target->port > USB_HUB_PORTS ||
      !operation || operation > 4 ||
      target->index > USB_MANAGED_DEVICE_CAPACITY ||
      (target->index == USB_MANAGED_DEVICE_CAPACITY &&
       (target->incarnation || target->generation)) ||
      (target->index < USB_MANAGED_DEVICE_CAPACITY && !target->incarnation) ||
      ((operation == IPC_USB_REQUEST_RECOVERY ||
        operation == IPC_USB_REQUEST_LIFECYCLE) &&
       (!target->generation ||
        target->index == USB_MANAGED_DEVICE_CAPACITY))) {
    result.reason = 5;
    return result;
  }
  usb_request_record_t *r = &records[target->port - 1];
  if (r->info.id && !terminal(r))
    return (usb_request_adoption_t){.admission=IPC_USB_REQUEST_BUSY, .reason=6};
  usb_request_target_t now;
  usb_init_info_t root;
  if (!target_snapshot(target->port, &now, &root) || !now.available) {
    result.reason = 2;
    return result;
  }
  if (!matches(target, &now))
    return (usb_request_adoption_t){.admission=IPC_USB_REQUEST_TARGET_STALE, .reason=7};
  if (now.epoch == UINT32_MAX || serial == UINT64_MAX)
    return (usb_request_adoption_t){.admission=IPC_USB_REQUEST_EXHAUSTED,
      .reason=now.epoch == UINT32_MAX ? 3 : 4};
  uint64_t replacements = r->info.replacements;
  uint64_t lost = r->info.unacknowledged_displacements;
  if (r->info.id) {
    replacements++;
    if (!r->info.acknowledged) lost++;
  }
  *r = (usb_request_record_t){.root_port=root.root_port, .hub_slot=root.slot_id};
  r->info = (usb_request_info_t){.id=++serial, .port=target->port,
    .operation=operation, .state=IPC_USB_REQUEST_QUEUED,
    .requester_context=sender, .requester_instance=caller.instance,
    .expected_epoch=target->epoch, .expected_index=target->index,
    .expected_incarnation=target->incarnation, .expected_generation=target->generation,
    .observed_index=USB_MANAGED_DEVICE_CAPACITY,
    .queued_us=timer_now_us(), .replacements=replacements,
    .unacknowledged_displacements=lost};
  return (usb_request_adoption_t){.admission=IPC_USB_REQUEST_ACCEPTED, .id=r->info.id};
}
static bool owner(const usb_request_record_t *r, unsigned int sender) {
  el0_context_info_t caller;
  return usb_hardware_authority_authorized(sender) &&
      el0_context_get_info(sender, &caller) && r->info.requester_context == sender &&
      r->info.requester_instance == caller.instance;
}
static uint32_t lookup(unsigned int sender, uint32_t port, uint64_t id,
    bool discover, usb_request_record_t **record) {
  *record = NULL;
  if (!port || port > USB_REQUEST_CAPACITY) return OBS_UNAVAILABLE;
  usb_request_record_t *r = &records[port - 1];
  if (!r->info.id) return discover ? OBS_ABSENT : id > serial ? OBS_FUTURE : OBS_LOST;
  if (!discover && id != r->info.id) return id > serial ? OBS_FUTURE : OBS_LOST;
  if (!owner(r, sender) && !application_authority_authorized(APPLICATION_GRANT_OBSERVATION,sender))
    return OBS_STALE; // Caller maps this private visibility denial to EACCES.
  if (terminal(r) && !r->inspected) {
    r->first_inspected_us = timer_now_us();
    r->inspected = true;
  }
  *record = r;
  return OBS_PRESENT;
}
uint32_t usb_requests_inspect(unsigned int sender, uint32_t port, uint64_t id,
    bool discover, usb_request_info_t *info) {
  *info = (usb_request_info_t){0};
  usb_request_record_t *r;
  uint32_t result = lookup(sender, port, id, discover, &r);
  if (r) *info = r->info;
  return result;
}
uint32_t usb_requests_timing(unsigned int sender, uint32_t port, uint64_t id,
    usb_request_timing_t *info) {
  *info = (usb_request_timing_t){0};
  usb_request_record_t *r;
  uint32_t result = lookup(sender, port, id, false, &r);
  if (r) *info = (usb_request_timing_t){.id=r->info.id,
    .submission_us=r->submission_us,
    .admission_delay_us=r->info.state == IPC_USB_REQUEST_QUEUED ||
      !r->info.owner_entered ? 0 : r->info.started_us - r->info.queued_us,
    .owner_us=r->owner_us, .completion_to_inspection_us=r->inspected ?
      r->first_inspected_us - r->info.finished_us : 0, .inspected=r->inspected,
    .maximum_midi_gap_us=maximum_midi_gap, .midi_passes=midi_passes,
    .maximum_midi_gap_valid=midi_gap_valid};
  return result;
}
uint32_t usb_requests_acknowledge(unsigned int sender, uint32_t port,
    uint64_t id, uint32_t *outcome) {
  *outcome = 0;
  if (!port || port > USB_REQUEST_CAPACITY) return OBS_UNAVAILABLE;
  usb_request_record_t *r = &records[port - 1];
  if (!r->info.id || r->info.id != id) return id > serial ? OBS_FUTURE : OBS_LOST;
  if (!owner(r, sender)) return OBS_STALE;
  *outcome = !terminal(r) ? IPC_USB_REQUEST_ACK_BUSY :
      r->info.acknowledged ? IPC_USB_REQUEST_ACK_AGAIN : IPC_USB_REQUEST_ACK_NEW;
  if (terminal(r)) r->info.acknowledged = true;
  return OBS_PRESENT;
}
void usb_requests_submission_time(uint32_t port, uint64_t id, uint64_t us) {
  if (port && port <= USB_REQUEST_CAPACITY && records[port - 1].info.id == id)
    records[port - 1].submission_us = us;
}
void usb_requests_revoke(unsigned int id, uint64_t instance) {
  for (unsigned int i = 0; i < USB_REQUEST_CAPACITY; i++) {
    usb_request_record_t *r = &records[i];
    if (r->info.state == IPC_USB_REQUEST_QUEUED &&
        r->info.requester_context == id && r->info.requester_instance == instance)
      finish(r, IPC_USB_REQUEST_CANCELLED, IPC_USB_REQUEST_AUTHORITY_LOST);
  }
}
void usb_requests_maintenance(bool available) {
  if (!el0_context_foreground_quiescent()) return;
  for (unsigned int i = 0; i < USB_REQUEST_CAPACITY; i++) {
    usb_request_record_t *r = &records[i];
    if (r->info.state != IPC_USB_REQUEST_QUEUED) continue;
    if (!usb_hardware_authority_live((unsigned int)r->info.requester_context,
        r->info.requester_instance))
      finish(r, IPC_USB_REQUEST_CANCELLED, IPC_USB_REQUEST_AUTHORITY_LOST);
    else if (!available)
      finish(r, IPC_USB_REQUEST_FAILED, IPC_USB_REQUEST_UNAVAILABLE);
  }
}
bool usb_requests_pending(void) {
  for (unsigned int i = 0; i < USB_REQUEST_CAPACITY; i++)
    if (records[i].info.state == IPC_USB_REQUEST_QUEUED) return true;
  return false;
}
void usb_requests_midi_boundary(void) {
  uint64_t now = timer_now_us();
  if (midi_boundary_valid) {
    uint64_t gap = now - midi_boundary;
    if (gap > maximum_midi_gap) maximum_midi_gap = gap;
    midi_gap_valid = true;
  }
  midi_boundary = now;
  midi_boundary_valid = true;
  midi_passes++;
}
static void observed(usb_request_record_t *r, const usb_request_target_t *target) {
  r->info.observed_index = target->index;
  r->info.observed_incarnation = target->incarnation;
  r->info.observed_generation = target->generation;
}
static uint32_t code_usb_enum_result_t(usb_enum_result_t value) {
  switch (value) {
    case USB_ENUM_OK: return IPC_USB_ENUM_OK;
    case USB_ENUM_NOT_READY: return IPC_USB_ENUM_NOT_READY;
    case USB_ENUM_ALREADY_ATTEMPTED: return IPC_USB_ENUM_ALREADY_ATTEMPTED;
    case USB_ENUM_PORT_FAILED: return IPC_USB_ENUM_PORT_FAILED;
    case USB_ENUM_DEVICE_NOT_FOUND: return IPC_USB_ENUM_DEVICE_NOT_FOUND;
    case USB_ENUM_UNSUPPORTED_SPEED: return IPC_USB_ENUM_UNSUPPORTED_SPEED;
    case USB_ENUM_RESET_FAILED: return IPC_USB_ENUM_RESET_FAILED;
    case USB_ENUM_SLOT_FAILED: return IPC_USB_ENUM_SLOT_FAILED;
    case USB_ENUM_PREPARE_FAILED: return IPC_USB_ENUM_PREPARE_FAILED;
    case USB_ENUM_ADDRESS_FAILED: return IPC_USB_ENUM_ADDRESS_FAILED;
    case USB_ENUM_DESCRIPTOR_FAILED: return IPC_USB_ENUM_DESCRIPTOR_FAILED;
    case USB_ENUM_MPS_FAILED: return IPC_USB_ENUM_MPS_FAILED;
    case USB_ENUM_CONFIG_FAILED: return IPC_USB_ENUM_CONFIG_FAILED;
    case USB_ENUM_PARSE_FAILED: return IPC_USB_ENUM_PARSE_FAILED;
    case USB_ENUM_SET_CONFIG_FAILED: return IPC_USB_ENUM_SET_CONFIG_FAILED;
    case USB_ENUM_VERIFY_CONFIG_FAILED: return IPC_USB_ENUM_VERIFY_CONFIG_FAILED;
    case USB_ENUM_BULK_CONFIG_FAILED: return IPC_USB_ENUM_BULK_CONFIG_FAILED;
    case USB_ENUM_SET_INTERFACE_FAILED: return IPC_USB_ENUM_SET_INTERFACE_FAILED;
    case USB_ENUM_MIDI_QUIRK_FAILED: return IPC_USB_ENUM_MIDI_QUIRK_FAILED;
    case USB_ENUM_DEBOUNCE_FAILED: return IPC_USB_ENUM_DEBOUNCE_FAILED;
  }
  return UINT32_MAX;
}
static uint32_t code_usb_recovery_result_t(usb_recovery_result_t value) {
  switch (value) {
    case USB_RECOVERY_READY: return 0;
    case USB_RECOVERY_READY_EP0_ERROR: return 1;
    case USB_RECOVERY_READY_EP0_LATE_SUCCESS: return 2;
    case USB_RECOVERY_NO_FAILED_DEVICE: return 3;
    case USB_RECOVERY_NO_CONFIRMED_SLOT: return 4;
    case USB_RECOVERY_ADDRESS_UNCONFIRMED: return 5;
    case USB_RECOVERY_BULK_ATTEMPTED: return 6;
    case USB_RECOVERY_ALREADY_QUIESCED: return 7;
    case USB_RECOVERY_EP0_ERROR_COMPLETION: return 8;
    case USB_RECOVERY_EP0_OUTCOME_UNKNOWN: return 9;
    case USB_RECOVERY_EP0_FAULT: return 10;
    case USB_RECOVERY_TRANSFER_BUSY: return 11;
    case USB_RECOVERY_TRANSFER_STATE_UNAVAILABLE: return 12;
  }
  return UINT32_MAX;
}
static uint32_t code_usb_enum_stage_t(usb_enum_stage_t value) {
  switch (value) {
    case USB_ENUM_STAGE_NONE: return 0;
    case USB_ENUM_STAGE_DISCOVER: return 1;
    case USB_ENUM_STAGE_ENABLE_SLOT: return 2;
    case USB_ENUM_STAGE_PREPARE: return 3;
    case USB_ENUM_STAGE_ADDRESS: return 4;
    case USB_ENUM_STAGE_DEVICE_DESCRIPTOR: return 5;
    case USB_ENUM_STAGE_CONFIGURATION_DESCRIPTOR: return 6;
    case USB_ENUM_STAGE_SELECT_CONFIGURATION: return 7;
    case USB_ENUM_STAGE_CONFIGURE_BULK: return 8;
    case USB_ENUM_STAGE_MIDI_QUIRK: return 9;
    case USB_ENUM_STAGE_COMPLETE: return 10;
  }
  return UINT32_MAX;
}
static uint32_t code_usb_hub_result_t(usb_hub_result_t value) {
  switch (value) {
    case USB_HUB_OK: return 0;
    case USB_HUB_INVALID_PORT: return 1;
    case USB_HUB_NOT_READY: return 2;
    case USB_HUB_TRANSFER_FAILED: return 3;
    case USB_HUB_INVALID_RESPONSE: return 4;
    case USB_HUB_DISCONNECTED: return 5;
    case USB_HUB_NOT_POWERED: return 6;
    case USB_HUB_RESET_TIMEOUT: return 7;
    case USB_HUB_RESET_FAILED: return 8;
    case USB_HUB_DEBOUNCE_TIMEOUT: return 9;
    case USB_HUB_OVERCURRENT: return 10;
  }
  return UINT32_MAX;
}
static uint32_t code_xhci_control_result_t(xhci_control_result_t value) {
  switch (value) {
    case XHCI_CONTROL_OK: return 0;
    case XHCI_CONTROL_NOT_READY: return 1;
    case XHCI_CONTROL_ALLOCATION_FAILED: return 2;
    case XHCI_CONTROL_DMA_FAILED: return 3;
    case XHCI_CONTROL_RING_FAILED: return 4;
    case XHCI_CONTROL_EVENT_FAILED: return 5;
    case XHCI_CONTROL_TIMEOUT: return 6;
    case XHCI_CONTROL_TRANSFER_FAILED: return 7;
  }
  return UINT32_MAX;
}
static void enumerate(usb_request_record_t *r) {
  usb_enum_info_t info = {0};
  usb_enum_result_t result = usb_enumerate_port((uint8_t)r->info.port, &info);
  r->info.subsystem_result = code_usb_enum_result_t(result == USB_ENUM_ALREADY_ATTEMPTED ? info.result : result);
  r->info.detail = info.detail;
  uint32_t stage = code_usb_enum_stage_t(info.stage);
  r->info.progress |= (uint64_t)(stage <= 10 ? stage : 0) << IPC_USB_REQUEST_STAGE_SHIFT;
  if (info.slot_attempted) r->info.progress |= IPC_USB_REQUEST_SLOT_ATTEMPTED;
  if (info.slot_confirmed) r->info.progress |= IPC_USB_REQUEST_SLOT_CONFIRMED;
  if (info.prepare_attempted) r->info.progress |= IPC_USB_REQUEST_PREPARE_ATTEMPTED;
  if (info.address_attempted) r->info.progress |= IPC_USB_REQUEST_ADDRESS_ATTEMPTED;
  if (info.bulk_attempted) r->info.progress |= IPC_USB_REQUEST_BULK_ATTEMPTED;
  if (info.ep0_operation_failed) r->info.progress |= IPC_USB_REQUEST_EP0_FAILED;
  usb_request_target_t after;
  if (!current_target(r, &after, false)) {
    finish(r, IPC_USB_REQUEST_STALE, IPC_USB_REQUEST_TARGET_CHANGED);
    return;
  }
  observed(r, &after);
  if (after.incarnation && after.incarnation != r->info.expected_incarnation)
    r->info.progress |= IPC_USB_REQUEST_ATTEMPT_RECORDED;
  if (result == USB_ENUM_ALREADY_ATTEMPTED)
    finish(r, IPC_USB_REQUEST_COMPLETE, IPC_USB_REQUEST_RECORDED);
  else if (result == USB_ENUM_OK)
    finish(r, IPC_USB_REQUEST_COMPLETE, IPC_USB_REQUEST_SUCCESS);
  else
    finish(r, IPC_USB_REQUEST_FAILED, result == USB_ENUM_NOT_READY ?
        IPC_USB_REQUEST_NOT_READY : IPC_USB_REQUEST_ENUMERATION_FAILED);
}
static void recover(usb_request_record_t *r) {
  usb_recovery_info_t info;
  if (!usb_enumeration_recovery_inspect_generation(
      (uint32_t)r->info.expected_generation, &info)) {
    finish(r, IPC_USB_REQUEST_FAILED, IPC_USB_REQUEST_UNAVAILABLE);
    return;
  }
  r->info.subsystem_result = code_usb_recovery_result_t(info.result);
  if (info.result != USB_RECOVERY_READY && info.result != USB_RECOVERY_READY_EP0_ERROR &&
      info.result != USB_RECOVERY_READY_EP0_LATE_SUCCESS) {
    finish(r, IPC_USB_REQUEST_FAILED, IPC_USB_REQUEST_INELIGIBLE);
    return;
  }
  if (!usb_enumeration_recovery_begin_generation((uint32_t)r->info.expected_generation)) {
    finish(r, IPC_USB_REQUEST_FAILED, IPC_USB_REQUEST_GATE_FAILED);
    return;
  }
  r->info.progress |= IPC_USB_REQUEST_GATE_CLOSED;
  if (!usb_lifecycle_arm_generation((uint32_t)r->info.expected_generation)) {
    finish(r, IPC_USB_REQUEST_FAILED, IPC_USB_REQUEST_GATE_CLOSED_UNARMED);
    return;
  }
  r->info.progress |= IPC_USB_REQUEST_ARMED;
  finish(r, IPC_USB_REQUEST_COMPLETE, IPC_USB_REQUEST_LIFECYCLE_ARMED);
}
static void refresh(usb_request_record_t *r) {
  usb_lifecycle_port_info_t lifecycle = {0};
  usb_hub_port_t hub = {0};
  bool life = r->info.operation == IPC_USB_REQUEST_LIFECYCLE;
  bool valid;
  if (life) {
    valid = usb_lifecycle_port_inspect_generation(
        (uint32_t)r->info.expected_generation, &lifecycle);
    r->info.subsystem_result = valid ? 0 : UINT32_MAX;
  } else {
    usb_hub_result_t result = usb_hub_port_status((uint8_t)r->info.port, &hub);
    valid = result == USB_HUB_OK;
    r->info.subsystem_result = code_usb_hub_result_t(result);
    r->info.detail = (code_xhci_control_result_t(hub.transfer_result) << 8) | hub.completion_code;
  }
  usb_request_target_t after;
  uint16_t change = life ? lifecycle.current_change : hub.change;
  if (!current_target(r, &after, true) || (valid && (change & 1U))) {
    finish(r, IPC_USB_REQUEST_STALE, IPC_USB_REQUEST_TARGET_CHANGED);
    return;
  }
  observed(r, &after);
  if (!valid) {
    finish(r, IPC_USB_REQUEST_FAILED, IPC_USB_REQUEST_REFRESH_FAILED);
    return;
  }
  r->info.progress |= IPC_USB_REQUEST_OBSERVATION_VALID;
  r->info.observation_us = timer_now_us();
  r->info.status = life ? lifecycle.current_status : hub.status;
  r->info.change = change;
  r->info.notification_sequence = lifecycle.last_sequence;
  r->info.notification_status = lifecycle.last_status;
  r->info.notification_change = lifecycle.last_change;
  xhci_connection_ownership_t ownership;
  if (xhci_downstream_connection_ownership(r->root_port, r->hub_slot,
      (uint8_t)r->info.port, &ownership)) {
    switch (ownership) {
      case XHCI_CONNECTION_UNOWNED: r->info.connection_owner = 1; break;
      case XHCI_CONNECTION_OWNED: r->info.connection_owner = 2; break;
      case XHCI_CONNECTION_UNCERTAIN: r->info.connection_owner = 3; break;
    }
  }
  finish(r, IPC_USB_REQUEST_COMPLETE, IPC_USB_REQUEST_SUCCESS);
}
bool usb_requests_step(void) {
  if (!el0_context_foreground_quiescent()) return false;
  const mmu_address_space_t *idle = mmu_kernel_address_space();
  if (!idle || mmu_current_root() != idle->root_physical || !mmu_kernel_valid())
    return false;
  for (unsigned int scanned = 0; scanned < USB_REQUEST_CAPACITY; scanned++) {
    unsigned int index = (cursor + scanned) % USB_REQUEST_CAPACITY;
    usb_request_record_t *r = &records[index];
    if (r->info.state != IPC_USB_REQUEST_QUEUED) continue;
    cursor = (index + 1) % USB_REQUEST_CAPACITY;
    if (!usb_hardware_authority_live((unsigned int)r->info.requester_context,
        r->info.requester_instance)) {
      finish(r, IPC_USB_REQUEST_CANCELLED, IPC_USB_REQUEST_AUTHORITY_LOST);
      return true;
    }
    usb_request_target_t now;
    if (!current_target(r, &now, true)) {
      finish(r, IPC_USB_REQUEST_STALE, IPC_USB_REQUEST_TARGET_CHANGED);
      return true;
    }
    if (!now.available) {
      finish(r, IPC_USB_REQUEST_FAILED, IPC_USB_REQUEST_UNAVAILABLE);
      return true;
    }
    r->info.state = IPC_USB_REQUEST_RUNNING;
    r->info.started_us = timer_now_us();
    r->info.owner_entered = true;
    uint64_t started = timer_now_us();
    if (r->info.operation == IPC_USB_REQUEST_ENUMERATION) enumerate(r);
    else if (r->info.operation == IPC_USB_REQUEST_RECOVERY) recover(r);
    else refresh(r);
    r->owner_us = timer_now_us() - started;
    return true;
  }
  return false;
}

bool usb_requests_dispatch_turn(void) {
  static bool explicit_turn;
  bool selected = explicit_turn;
  explicit_turn = !explicit_turn;
  return selected && usb_requests_pending() && usb_requests_step();
}
