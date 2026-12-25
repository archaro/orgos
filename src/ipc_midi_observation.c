#include "ipc_internal.h"
#include "ipc_application.h"
#include "observation_wire.h"
#include "memory_observation_authority.h"
#include "syscall_abi.h"
#include "usb_enumerate.h"
#include "usb.h"
#include "usb_midi_rx.h"
#include "midi_input.h"
#include "midi_output.h"
#include "xhci.h"
#include "xhci_transfer.h"
#include "pcie.h"

_Static_assert(USB_MANAGED_DEVICE_CAPACITY == 4 && USB_CHANGE_HISTORY_CAPACITY == 16 &&
    MIDI_INPUT_MAX_CABLES == 16 && USB_MIDI_MAX_CABLES == 16, "Observation capacities");
_Static_assert(MIDI_INPUT_QUEUE_CAPACITY == 64 &&
    MIDI_OUTPUT_QUEUE_CAPACITY == 64 && USB_MIDI_RX_QUEUE_CAPACITY == 64 &&
    XHCI_BULK_IN_QUEUE_CAPACITY == 16, "Observation queue bounds");
#include "midi_abi.h"
static uint64_t code_usb_midi_rx_state_t(usb_midi_rx_state_t value) {
  switch (value) {
    case USB_MIDI_RX_IDLE: return 0;
    case USB_MIDI_RX_RUNNING: return 1;
    case USB_MIDI_RX_DISCONNECTED: return 2;
    case USB_MIDI_RX_FAILED: return 3;
  }
  return UINT64_MAX;
}
static uint64_t code_midi_output_state_t(midi_output_state_t value) {
  switch (value) {
    case MIDI_OUTPUT_IDLE: return 0;
    case MIDI_OUTPUT_RUNNING: return 1;
    case MIDI_OUTPUT_STOPPED: return 2;
    case MIDI_OUTPUT_DISCONNECTED: return 3;
    case MIDI_OUTPUT_FAILED: return 4;
  }
  return UINT64_MAX;
}
static bool shape(uint64_t op, size_t *length, size_t *size, bool *restricted,
    unsigned int *kind, const uint64_t **limits) {
  switch (op) {
    case IPC_MIDI_RECEIVER: {
      static const uint64_t bounds[] = {
      UINT32_MAX, 3, 255, 16, UINT64_MAX, UINT64_MAX, UINT64_MAX,
      UINT32_MAX, 64, 64, 1, UINT64_MAX};
      *length = 8;*size = IPC_MIDI_RECEIVER_SIZE;
      *restricted = true;*kind = 3;*limits = bounds;return true;
    }
    case IPC_MIDI_INPUT: {
      static const uint64_t bounds[] = {
      UINT32_MAX, 16, 1, 1, 1, 65535, UINT64_MAX, UINT64_MAX, UINT64_MAX,
      UINT64_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX,
      UINT64_MAX, UINT64_MAX, 1024, 1024, 16};
      *length = 8;*size = IPC_MIDI_INPUT_SIZE;
      *restricted = true;*kind = 3;*limits = bounds;return true;
    }
    case IPC_MIDI_INPUT_CABLE: {
      static const uint64_t bounds[] = {
      UINT32_MAX, 15, 1, UINT64_MAX, UINT64_MAX, 64, 64, 1, 64};
      *length = 16;*size = IPC_MIDI_INPUT_CABLE_SIZE;
      *restricted = true;*kind = 5;*limits = bounds;return true;
    }
    case IPC_MIDI_OUTPUT: {
      static const uint64_t bounds[] = {
      UINT32_MAX, 4, 255, 16, UINT64_MAX, UINT64_MAX, UINT64_MAX,
      UINT64_MAX, UINT64_MAX, 64, 64, 16, UINT32_MAX, 1, 15, 3, UINT64_MAX,
      UINT64_MAX, UINT64_MAX, UINT32_MAX, UINT64_MAX};
      *length = 8;*size = IPC_MIDI_OUTPUT_SIZE;
      *restricted = true;*kind = 3;*limits = bounds;return true;
    }
    case IPC_MIDI_OUTPUT_LOSSES: {
      static const uint64_t bounds[] = {
      UINT64_MAX, UINT64_MAX, UINT32_MAX, UINT32_MAX, 1, UINT32_MAX, 4,
      UINT32_MAX, UINT32_MAX, UINT32_MAX};
      *length = 0;*size = IPC_MIDI_OUTPUT_LOSSES_SIZE;
      *restricted = true;*kind = 0;*limits = bounds;return true;
    }
  }
  return false;
}
static uint32_t observe(uint64_t operation, uint32_t index, uint64_t identity,
    const usb_device_t *device, uint64_t *v) {
  (void)identity;
  switch (operation) {
    case IPC_MIDI_RECEIVER: {
      usb_midi_rx_info_t i;
      if (!usb_midi_rx_get_info(device->generation, &i)) return OBS_ABSENT;
      v[0] = device->generation; // generation
      v[1] = code_usb_midi_rx_state_t(i.state); // state
      v[2] = i.slot_id; // slot
      v[3] = i.cables; // cables
      v[4] = i.transfers; // transfers
      v[5] = i.events; // events
      v[6] = i.rejected; // rejected
      v[7] = i.staged; // staged
      v[8] = i.queue_depth; // queue_depth
      v[9] = i.queue_peak; // queue_peak
      v[10] = i.discard_unclaimed; // discard_unclaimed
      v[11] = i.unclaimed_dropped; // unclaimed_dropped
      return OBS_PRESENT;
    }
    case IPC_MIDI_INPUT: {
      // Single foreground claim; refresh this private copy for every query.
      static midi_input_info_t i;
      if (!midi_input_get_info(device->generation, &i)) return OBS_ABSENT;
      if (i.cables>MIDI_INPUT_MAX_CABLES) return OBS_UNAVAILABLE;
      v[0] = device->generation; // generation
      v[1] = i.cables; // cables
      v[2] = i.attached; // attached
      v[3] = i.lost; // lost
      v[4] = 1; // Published port_filtered slot; all input is cable-selected.
      v[5] = i.open_cables; // open_cables
      v[6] = i.unclaimed_packets; // unclaimed_packets
      v[7] = i.closed_events; // closed_events
      v[8] = i.packets; // packets
      v[9] = i.malformed; // malformed
      v[10] = i.short_messages; // short_messages
      v[11] = i.sysex_begins; // sysex_begins
      v[12] = i.sysex_bytes; // sysex_bytes
      v[13] = i.sysex_ends; // sysex_ends
      v[14] = i.sysex_aborts; // sysex_aborts
      v[15] = i.fifo_losses; // fifo_losses
      v[16] = i.queue_depth; // queue_depth
      v[17] = i.queue_peak; // queue_peak
      v[18] = i.pending_aborts; // pending_aborts
      return OBS_PRESENT;
    }
    case IPC_MIDI_INPUT_CABLE: {
      // Single foreground claim; refresh this private copy for every query.
      static midi_input_info_t i;
      if (!midi_input_get_info(device->generation, &i)) return OBS_ABSENT;
      if (i.cables>MIDI_INPUT_MAX_CABLES) return OBS_UNAVAILABLE;
      if (index >= i.cables) return OBS_ABSENT;
      const midi_input_cable_info_t *c = &i.cable[index];
      v[0] = device->generation; // generation
      v[1] = index; // cable
      v[2] = c->data_lost; // data_lost
      v[3] = c->overflow_packets; // overflow_packets
      v[4] = c->dropped_packets; // dropped_packets
      v[5] = c->queue_depth; // queue_depth
      v[6] = c->queue_peak; // queue_peak
      v[7] = c->pending_abort; // pending_abort
      v[8] = MIDI_INPUT_QUEUE_CAPACITY; // capacity
      return OBS_PRESENT;
    }
    case IPC_MIDI_OUTPUT: {
      midi_output_info_t i;
      if (!midi_output_get_info(device->generation, &i)) return OBS_ABSENT;
      v[0] = device->generation; // generation
      v[1] = code_midi_output_state_t(i.state); // state
      v[2] = i.slot_id; // slot
      v[3] = i.cables; // cables
      v[4] = i.accepted; // accepted
      v[5] = i.confirmed; // confirmed
      v[6] = i.transfers; // transfers
      v[7] = i.failures; // failures
      v[8] = i.full_rejections; // full_rejections
      v[9] = i.queue_depth; // queue_depth
      v[10] = i.queue_peak; // queue_peak
      v[11] = i.in_flight; // in_flight
      v[12] = i.last_error; // last_error
      v[13] = i.sysex_active; // sysex_active
      v[14] = i.sysex_cable; // sysex_cable
      v[15] = i.sysex_staged; // sysex_staged
      v[16] = i.sysex_started; // sysex_started
      v[17] = i.sysex_completed; // sysex_completed
      v[18] = i.sysex_payload_bytes; // sysex_payload_bytes
      v[19] = i.sysex_fragments; // sysex_fragments
      v[20] = i.sysex_cancelled; // sysex_cancelled
      return OBS_PRESENT;
    }
    case IPC_MIDI_OUTPUT_LOSSES: {
      midi_output_loss_info_t i;
      if (!midi_output_loss_get_info(&i)) return OBS_UNAVAILABLE;
      bool valid = i.last_generation != 0;
      v[0] = i.not_submitted; // not_submitted
      v[1] = i.submitted_unconfirmed; // submitted_unconfirmed
      v[2] = i.loss_events; // loss_events
      v[3] = i.invariant_violations; // invariant_violations
      v[4] = valid; // last_valid
      v[5] = valid?i.last_generation:0; // last_generation
      v[6] = valid?code_midi_output_state_t(i.last_state):0; // last_state
      v[7] = valid?i.last_error:0; // last_error
      v[8] = valid?i.last_not_submitted:0; // last_not_submitted
      v[9] = valid?i.last_submitted_unconfirmed:0; // last_submitted_unconfirmed
      return OBS_PRESENT;
    }
  }
  return OBS_UNAVAILABLE;
}
ipc_result_t ipc_midi_observation(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply, size_t capacity) {
  if (operation >= IPC_MIDI_READ && operation <= IPC_MIDI_RESOURCE_READINESS)
    return ipc_midi_io(sender,operation,request,length,reply,capacity);
  if (operation >= IPC_MIDI_DEFINITION_NEXT && operation <= IPC_MIDI_CHANGE_DEQUEUE)
    return ipc_midi_ports(sender, operation, request, length, reply, capacity);
  if (operation >= IPC_MIDI_AUTO_STATUS)
    return ipc_midi_policy(sender, operation, request, length, reply, capacity);
  if (!ipc_application_eligible(sender)) return (ipc_result_t){SYSCALL_EACCES, 0};
  size_t expected, size;bool restricted;unsigned int kind;const uint64_t *limits;
  if (!shape(operation, &expected, &size, &restricted, &kind, &limits))
    return (ipc_result_t){SYSCALL_ENOSYS, 0};
  if (restricted && !memory_observation_authority_authorized(sender))
    return (ipc_result_t){SYSCALL_EACCES, 0};
  if (length != expected || (expected && !request) ||
      (expected && kind != 4 && kind != 5 && obs_get32(request+4)) ||
      (kind == 5 && obs_get64(request+8)))return (ipc_result_t){SYSCALL_EINVAL, 0};
  if (capacity<size)return (ipc_result_t){SYSCALL_ENOBUFS, 0};
  uint32_t index = expected?obs_get32(request):0;
  uint64_t identity = kind == 4?obs_get64(request):kind == 2?obs_get64(request+8):0;
  if ((kind == 2 && !identity) || (kind == 3 && !index) || (kind == 4 && !identity) ||
      (kind == 5 && (!index || obs_get32(request+4) >= MIDI_INPUT_MAX_CABLES)))
    return (ipc_result_t){SYSCALL_EINVAL, 0};
  usb_device_t device = {0};uint32_t result = OBS_PRESENT;
  if (kind == 3 || kind == 5) {
    if (!usb_get_device_by_generation(index, &device))result = OBS_STALE;
    index = kind == 5?obs_get32(request+4):index;
  }
  uint64_t values[OBS_MAX_FIELDS] = {0};
  if (result == OBS_PRESENT)result = observe(operation, index, identity, &device, values);
  if (result == OBS_PRESENT)
    for (size_t i = 0;i<(size-8)/8;i++)if (values[i]>limits[i])result = OBS_UNAVAILABLE;
  obs_publish(reply, size, result, values);
  return (ipc_result_t){SYSCALL_OK, size};
}
