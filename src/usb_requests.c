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
  return r->info.state==USB_REQUEST_COMPLETE || r->info.state==USB_REQUEST_FAILED ||
      r->info.state==USB_REQUEST_STALE || r->info.state==USB_REQUEST_CANCELLED;
}
static void finish(usb_request_record_t *r, usb_request_state_t state,
    usb_request_outcome_t outcome) {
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
    usb_request_operation_t operation, const usb_request_target_t *target) {
  usb_request_adoption_t result = {.admission=USB_REQUEST_REJECTED, .reason=1};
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
      ((operation == USB_REQUEST_RECOVERY ||
        operation == USB_REQUEST_LIFECYCLE) &&
       (!target->generation ||
        target->index == USB_MANAGED_DEVICE_CAPACITY))) {
    result.reason = 5;
    return result;
  }
  usb_request_record_t *r = &records[target->port - 1];
  if (r->info.id && !terminal(r))
    return (usb_request_adoption_t){.admission=USB_REQUEST_BUSY, .reason=6};
  usb_request_target_t now;
  usb_init_info_t root;
  if (!target_snapshot(target->port, &now, &root) || !now.available) {
    result.reason = 2;
    return result;
  }
  if (!matches(target, &now))
    return (usb_request_adoption_t){.admission=USB_REQUEST_TARGET_STALE, .reason=7};
  if (now.epoch == UINT32_MAX || serial == UINT64_MAX)
    return (usb_request_adoption_t){.admission=USB_REQUEST_EXHAUSTED,
      .reason=now.epoch == UINT32_MAX ? 3 : 4};
  uint64_t replacements = r->info.replacements;
  uint64_t lost = r->info.unacknowledged_displacements;
  if (r->info.id) {
    replacements++;
    if (!r->info.acknowledged) lost++;
  }
  *r = (usb_request_record_t){.root_port=root.root_port, .hub_slot=root.slot_id};
  r->info = (usb_request_info_t){.id=++serial, .port=target->port,
    .operation=operation, .state=USB_REQUEST_QUEUED,
    .requester_context=sender, .requester_instance=caller.instance,
    .expected_epoch=target->epoch, .expected_index=target->index,
    .expected_incarnation=target->incarnation, .expected_generation=target->generation,
    .observed_index=USB_MANAGED_DEVICE_CAPACITY,
    .queued_us=timer_now_us(), .replacements=replacements,
    .unacknowledged_displacements=lost};
  return (usb_request_adoption_t){.admission=USB_REQUEST_ACCEPTED, .id=r->info.id};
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
    .admission_delay_us=r->info.state == USB_REQUEST_QUEUED ||
      !r->info.owner_entered ? 0 : r->info.started_us - r->info.queued_us,
    .owner_us=r->owner_us, .completion_to_inspection_us=r->inspected ?
      r->first_inspected_us - r->info.finished_us : 0, .inspected=r->inspected,
    .maximum_midi_gap_us=maximum_midi_gap, .midi_passes=midi_passes,
    .maximum_midi_gap_valid=midi_gap_valid};
  return result;
}
uint32_t usb_requests_acknowledge(unsigned int sender, uint32_t port,
    uint64_t id, usb_request_ack_t *outcome) {
  *outcome = 0;
  if (!port || port > USB_REQUEST_CAPACITY) return OBS_UNAVAILABLE;
  usb_request_record_t *r = &records[port - 1];
  if (!r->info.id || r->info.id != id) return id > serial ? OBS_FUTURE : OBS_LOST;
  if (!owner(r, sender)) return OBS_STALE;
  *outcome = !terminal(r) ? USB_REQUEST_ACK_BUSY :
      r->info.acknowledged ? USB_REQUEST_ACK_AGAIN : USB_REQUEST_ACK_NEW;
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
    if (r->info.state == USB_REQUEST_QUEUED &&
        r->info.requester_context == id && r->info.requester_instance == instance)
      finish(r, USB_REQUEST_CANCELLED, USB_REQUEST_AUTHORITY_LOST);
  }
}
void usb_requests_maintenance(bool available) {
  if (!el0_context_foreground_quiescent()) return;
  for (unsigned int i = 0; i < USB_REQUEST_CAPACITY; i++) {
    usb_request_record_t *r = &records[i];
    if (r->info.state != USB_REQUEST_QUEUED) continue;
    if (!usb_hardware_authority_live((unsigned int)r->info.requester_context,
        r->info.requester_instance))
      finish(r, USB_REQUEST_CANCELLED, USB_REQUEST_AUTHORITY_LOST);
    else if (!available)
      finish(r, USB_REQUEST_FAILED, USB_REQUEST_UNAVAILABLE);
  }
}
bool usb_requests_pending(void) {
  for (unsigned int i = 0; i < USB_REQUEST_CAPACITY; i++)
    if (records[i].info.state == USB_REQUEST_QUEUED) return true;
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





static void enumerate(usb_request_record_t *r) {
  usb_enum_info_t info = {0};
  usb_enum_result_t result = usb_enumerate_port((uint8_t)r->info.port, &info);
  r->info.result.enumeration = result == USB_ENUM_ALREADY_ATTEMPTED ? info.result : result;
  r->info.detail = info.detail;
  r->info.stage=info.stage;
  if (info.slot_attempted) r->info.progress |= USB_REQUEST_SLOT_ATTEMPTED;
  if (info.slot_confirmed) r->info.progress |= USB_REQUEST_SLOT_CONFIRMED;
  if (info.prepare_attempted) r->info.progress |= USB_REQUEST_PREPARE_ATTEMPTED;
  if (info.address_attempted) r->info.progress |= USB_REQUEST_ADDRESS_ATTEMPTED;
  if (info.bulk_attempted) r->info.progress |= USB_REQUEST_BULK_ATTEMPTED;
  if (info.ep0_operation_failed) r->info.progress |= USB_REQUEST_EP0_FAILED;
  usb_request_target_t after;
  if (!current_target(r, &after, false)) {
    finish(r, USB_REQUEST_STALE, USB_REQUEST_TARGET_CHANGED);
    return;
  }
  observed(r, &after);
  if (after.incarnation && after.incarnation != r->info.expected_incarnation)
    r->info.progress |= USB_REQUEST_ATTEMPT_RECORDED;
  if (result == USB_ENUM_ALREADY_ATTEMPTED)
    finish(r, USB_REQUEST_COMPLETE, USB_REQUEST_RECORDED);
  else if (result == USB_ENUM_OK)
    finish(r, USB_REQUEST_COMPLETE, USB_REQUEST_SUCCESS);
  else
    finish(r, USB_REQUEST_FAILED, result == USB_ENUM_NOT_READY ?
        USB_REQUEST_NOT_READY : USB_REQUEST_ENUMERATION_FAILED);
}
static void recover(usb_request_record_t *r) {
  usb_recovery_info_t info;
  if (!usb_enumeration_recovery_inspect_generation(
      (uint32_t)r->info.expected_generation, &info)) {
    finish(r, USB_REQUEST_FAILED, USB_REQUEST_UNAVAILABLE);
    return;
  }
  r->info.result.recovery = info.result;
  if (info.result != USB_RECOVERY_READY && info.result != USB_RECOVERY_READY_EP0_ERROR &&
      info.result != USB_RECOVERY_READY_EP0_LATE_SUCCESS) {
    finish(r, USB_REQUEST_FAILED, USB_REQUEST_INELIGIBLE);
    return;
  }
  if (!usb_enumeration_recovery_begin_generation((uint32_t)r->info.expected_generation)) {
    finish(r, USB_REQUEST_FAILED, USB_REQUEST_GATE_FAILED);
    return;
  }
  r->info.progress |= USB_REQUEST_GATE_CLOSED;
  if (!usb_lifecycle_arm_generation((uint32_t)r->info.expected_generation)) {
    finish(r, USB_REQUEST_FAILED, USB_REQUEST_GATE_CLOSED_UNARMED);
    return;
  }
  r->info.progress |= USB_REQUEST_ARMED;
  finish(r, USB_REQUEST_COMPLETE, USB_REQUEST_LIFECYCLE_ARMED);
}
static void refresh(usb_request_record_t *r) {
  usb_lifecycle_port_info_t lifecycle = {0};
  usb_hub_port_t hub = {0};
  bool life = r->info.operation == USB_REQUEST_LIFECYCLE;
  bool valid;
  if (life) {
    valid = usb_lifecycle_port_inspect_generation(
        (uint32_t)r->info.expected_generation, &lifecycle);
    r->info.result.lifecycle_valid = valid;
  } else {
    usb_hub_result_t result = usb_hub_port_status((uint8_t)r->info.port, &hub);
    valid = result == USB_HUB_OK;
    r->info.result.hub = result;
    r->info.transfer_result=hub.transfer_result;
    r->info.completion_code=hub.completion_code;
  }
  usb_request_target_t after;
  uint16_t change = life ? lifecycle.current_change : hub.change;
  if (!current_target(r, &after, true) || (valid && (change & 1U))) {
    finish(r, USB_REQUEST_STALE, USB_REQUEST_TARGET_CHANGED);
    return;
  }
  observed(r, &after);
  if (!valid) {
    finish(r, USB_REQUEST_FAILED, USB_REQUEST_REFRESH_FAILED);
    return;
  }
  r->info.progress |= USB_REQUEST_OBSERVATION_VALID;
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
  finish(r, USB_REQUEST_COMPLETE, USB_REQUEST_SUCCESS);
}
bool usb_requests_step(void) {
  if (!el0_context_foreground_quiescent()) return false;
  const mmu_address_space_t *idle = mmu_kernel_address_space();
  if (!idle || mmu_current_root() != idle->root_physical || !mmu_kernel_valid())
    return false;
  for (unsigned int scanned = 0; scanned < USB_REQUEST_CAPACITY; scanned++) {
    unsigned int index = (cursor + scanned) % USB_REQUEST_CAPACITY;
    usb_request_record_t *r = &records[index];
    if (r->info.state != USB_REQUEST_QUEUED) continue;
    cursor = (index + 1) % USB_REQUEST_CAPACITY;
    if (!usb_hardware_authority_live((unsigned int)r->info.requester_context,
        r->info.requester_instance)) {
      finish(r, USB_REQUEST_CANCELLED, USB_REQUEST_AUTHORITY_LOST);
      return true;
    }
    usb_request_target_t now;
    if (!current_target(r, &now, true)) {
      finish(r, USB_REQUEST_STALE, USB_REQUEST_TARGET_CHANGED);
      return true;
    }
    if (!now.available) {
      finish(r, USB_REQUEST_FAILED, USB_REQUEST_UNAVAILABLE);
      return true;
    }
    r->info.state = USB_REQUEST_RUNNING;
    r->info.started_us = timer_now_us();
    r->info.owner_entered = true;
    uint64_t started = timer_now_us();
    if (r->info.operation == USB_REQUEST_ENUMERATION) enumerate(r);
    else if (r->info.operation == USB_REQUEST_RECOVERY) recover(r);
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
