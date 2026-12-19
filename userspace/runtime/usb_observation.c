#include <orgos/usb.h>
#include "observation_internal.h"

orgos_usb_controller_result_t orgos_usb_get_controller(void) {
  orgos_usb_controller_result_t r = {0};
  uint64_t v[10] = {0};
  static const uint64_t limits[] = {
      65535, 255, 65535, 255, 255, 1, 1, 1, 1, 1};
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_CONTROLLER,
      NULL, 0, v, limits, 10, 3, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.version = v[0];
  r.info.max_slots = v[1];
  r.info.max_interrupters = v[2];
  r.info.max_ports = v[3];
  r.info.capability_bytes = v[4];
  r.info.memory_decode = v[5];
  r.info.bus_master = v[6];
  r.info.halted = v[7];
  r.info.not_ready = v[8];
  r.info.address_64bit = v[9];
  return r;
}

orgos_usb_controller_raw_result_t orgos_usb_get_controller_raw(void) {
  orgos_usb_controller_raw_result_t r = {0};
  uint64_t v[10] = {0};
  static const uint64_t limits[] = {
      65535, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX,
      UINT32_MAX, UINT64_MAX, UINT64_MAX, UINT32_MAX};
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_CONTROLLER_RAW,
      NULL, 0, v, limits, 10, 3, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.pci_command = v[0];
  r.info.runtime_offset = v[1];
  r.info.doorbell_offset = v[2];
  r.info.command = v[3];
  r.info.status = v[4];
  r.info.pagesize = v[5];
  r.info.config = v[6];
  r.info.command_ring = v[7];
  r.info.dcbaa = v[8];
  r.info.hccparams1 = v[9];
  return r;
}

orgos_usb_events_result_t orgos_usb_get_events(void) {
  orgos_usb_events_result_t r = {0};
  uint64_t v[19] = {0};
  static const uint64_t limits[] = {
      UINT32_MAX, 255, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX,
      UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX,
      UINT32_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX, UINT32_MAX,
      UINT32_MAX, UINT32_MAX, 1};
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_EVENTS,
      NULL, 0, v, limits, 19, 3, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.port_changes = v[0];
  r.info.last_port = v[1];
  r.info.command_events = v[2];
  r.info.transfer_events = v[3];
  r.info.read_errors = v[4];
  r.info.unhandled_events = v[5];
  r.info.unsupported_events = v[6];
  r.info.unmatched_events = v[7];
  r.info.duplicate_events = v[8];
  r.info.port_queue_depth = v[9];
  r.info.port_queue_peak = v[10];
  r.info.port_queue_overflows = v[11];
  r.info.service_calls = v[12];
  r.info.service_events = v[13];
  r.info.sync_in_services = v[14];
  r.info.service_failures = v[15];
  r.info.processed = v[16];
  r.info.failures = v[17];
  r.info.root_fault = v[18];
  return r;
}

orgos_usb_event_raw_result_t orgos_usb_get_event_raw(void) {
  orgos_usb_event_raw_result_t r = {0};
  uint64_t v[7] = {0};
  static const uint64_t limits[] = {
      UINT32_MAX, UINT32_MAX, UINT64_MAX, UINT32_MAX, UINT32_MAX,
      UINT32_MAX, 255};
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_EVENT_RAW,
      NULL, 0, v, limits, 7, 3, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.last_status = v[0];
  r.info.last_control = v[1];
  r.info.unhandled_parameter = v[2];
  r.info.unhandled_status = v[3];
  r.info.unhandled_control = v[4];
  r.info.last_portsc = v[5];
  r.info.last_completion = v[6];
  return r;
}

orgos_usb_protocol_result_t orgos_usb_get_protocol(uint32_t index) {
  orgos_usb_protocol_result_t r = {0};
  uint64_t v[8] = {0};
  static const uint64_t limits[] = {
      255, 255, 255, UINT32_MAX, 255, 255, 31, 15};
  unsigned char request[8] = {0};
  observation_put32(request, index);
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_PROTOCOL,
      request, sizeof(request), v, limits, 8, 7, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.index = v[0];
  r.info.major = v[1];
  r.info.minor = v[2];
  r.info.name = v[3];
  r.info.first_port = v[4];
  r.info.port_count = v[5];
  r.info.slot_type = v[6];
  r.info.speed_ids = v[7];
  if (r.info.index != index)
    return (orgos_usb_protocol_result_t){.call = observation_bad()};
  return r;
}

orgos_usb_root_port_result_t orgos_usb_get_root_port(uint32_t index) {
  orgos_usb_root_port_result_t r = {0};
  uint64_t v[16] = {0};
  static const uint64_t limits[] = {
      254, 255, 15, 15, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
  unsigned char request[8] = {0};
  observation_put32(request, index);
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_ROOT_PORT,
      request, sizeof(request), v, limits, 16, 7, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.index = v[0];
  r.info.port = v[1];
  r.info.speed = v[2];
  r.info.link = v[3];
  r.info.connected = v[4];
  r.info.enabled = v[5];
  r.info.overcurrent = v[6];
  r.info.resetting = v[7];
  r.info.powered = v[8];
  r.info.connect_change = v[9];
  r.info.enable_change = v[10];
  r.info.warm_reset_change = v[11];
  r.info.overcurrent_change = v[12];
  r.info.reset_change = v[13];
  r.info.link_change = v[14];
  r.info.config_error_change = v[15];
  if (r.info.index != index)
    return (orgos_usb_root_port_result_t){.call = observation_bad()};
  if (r.info.port != index + 1)
    return (orgos_usb_root_port_result_t){.call=observation_bad()};
  return r;
}

orgos_usb_root_port_raw_result_t orgos_usb_get_root_port_raw(uint32_t index) {
  orgos_usb_root_port_raw_result_t r = {0};
  uint64_t v[3] = {0};
  static const uint64_t limits[] = {254, 255, UINT32_MAX};
  unsigned char request[8] = {0};
  observation_put32(request, index);
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_ROOT_PORT_RAW,
      request, sizeof(request), v, limits, 3, 7, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.index = v[0];
  r.info.port = v[1];
  r.info.portsc = v[2];
  if (r.info.index != index)
    return (orgos_usb_root_port_raw_result_t){.call = observation_bad()};
  if (r.info.port != index + 1)
    return (orgos_usb_root_port_raw_result_t){.call=observation_bad()};
  return r;
}

orgos_usb_device_result_t orgos_usb_get_device(uint32_t index) {
  orgos_usb_device_result_t r = {0};
  uint64_t v[14] = {0};
  static const uint64_t limits[] = {
      3, UINT64_MAX, UINT32_MAX, 255, 255, 255, 255, 127, 65535, 65535, 5,
      6, 1, 1};
  unsigned char request[8] = {0};
  observation_put32(request, index);
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_DEVICE,
      request, sizeof(request), v, limits, 14, 23, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.index = v[0];
  r.info.incarnation = v[1];
  r.info.generation = v[2];
  r.info.root_port = v[3];
  r.info.parent_slot = v[4];
  r.info.parent_port = v[5];
  r.info.slot = v[6];
  r.info.address = v[7];
  r.info.vendor = v[8];
  r.info.product = v[9];
  r.info.speed = v[10];
  r.info.state = v[11];
  r.info.attempted = v[12];
  r.info.enumerated = v[13];
  if (r.info.index != index)
    return (orgos_usb_device_result_t){.call = observation_bad()};
  if (!r.info.incarnation || (r.info.enumerated && (!r.info.attempted || !r.info.generation)))
    return (orgos_usb_device_result_t){.call = observation_bad()};
  return r;
}

orgos_usb_enumeration_result_t orgos_usb_get_enumeration(uint32_t index, uint64_t incarnation) {
  orgos_usb_enumeration_result_t r = {0};
  uint64_t v[22] = {0};
  static const uint64_t limits[] = {3, UINT64_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, 255, 255, 255, 255, 127, 65535, 65535, UINT32_MAX, 65535, 10, 1, 1, 1, 1, 1, 1, 7};
  unsigned char request[16] = {0};
  observation_put32(request, index);
  observation_put64(request+8, incarnation);
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_ENUMERATION,
      request, sizeof(request), v, limits, 22, 27, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.index = v[0];
  r.info.incarnation = v[1];
  r.info.generation = v[2];
  r.info.result = v[3];
  r.info.detail = v[4];
  r.info.hub_ports = v[5];
  r.info.hub_port = v[6];
  r.info.speed = v[7];
  r.info.slot = v[8];
  r.info.address = v[9];
  r.info.vendor = v[10];
  r.info.product = v[11];
  r.info.quirks = v[12];
  r.info.config_length = v[13];
  r.info.stage = v[14];
  r.info.slot_attempted = v[15];
  r.info.slot_confirmed = v[16];
  r.info.prepare_attempted = v[17];
  r.info.address_attempted = v[18];
  r.info.bulk_attempted = v[19];
  r.info.ep0_failed = v[20];
  r.info.ep0_result = v[21];
  if (r.info.index != index || r.info.incarnation != incarnation || !incarnation)
    return (orgos_usb_enumeration_result_t){.call = observation_bad()};
  if ((r.info.result > 2 && r.info.result < 6) || r.info.result == 8 ||
      r.info.result > 23)
    return (orgos_usb_enumeration_result_t){.call=observation_bad()};
  return r;
}

orgos_usb_enumeration_midi_result_t orgos_usb_get_enumeration_midi(uint32_t index, uint64_t incarnation) {
  orgos_usb_enumeration_midi_result_t r = {0};
  uint64_t v[15] = {0};
  static const uint64_t limits[] = {
      3, UINT64_MAX, UINT32_MAX, 255, 255, 255, 255, 255, 16, 16, 65535,
      65535, 1, 1, 1};
  unsigned char request[16] = {0};
  observation_put32(request, index);
  observation_put64(request+8, incarnation);
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_ENUMERATION_MIDI,
      request, sizeof(request), v, limits, 15, 27, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.index = v[0];
  r.info.incarnation = v[1];
  r.info.generation = v[2];
  r.info.configuration = v[3];
  r.info.interface = v[4];
  r.info.alternate = v[5];
  r.info.bulk_in = v[6];
  r.info.bulk_out = v[7];
  r.info.in_cables = v[8];
  r.info.out_cables = v[9];
  r.info.in_mps = v[10];
  r.info.out_mps = v[11];
  r.info.midi_found = v[12];
  r.info.in_found = v[13];
  r.info.out_found = v[14];
  if (r.info.index != index || r.info.incarnation != incarnation || !incarnation)
    return (orgos_usb_enumeration_midi_result_t){.call = observation_bad()};
  return r;
}

orgos_usb_hub_notification_result_t orgos_usb_get_hub_notification(void) {
  orgos_usb_hub_notification_result_t r = {0};
  uint64_t v[9] = {0};
  static const uint64_t limits[] = {
      3, 255, 31, 255, 255, 65535, UINT64_MAX, UINT32_MAX, UINT32_MAX};
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_HUB_NOTIFICATION,
      NULL, 0, v, limits, 9, 19, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.state = v[0];
  r.info.slot = v[1];
  r.info.endpoint = v[2];
  r.info.completion = v[3];
  r.info.length = v[4];
  r.info.changes = v[5];
  r.info.transfer_trb = v[6];
  r.info.notifications = v[7];
  r.info.ring_wraps = v[8];
  return r;
}

orgos_usb_hub_cached_result_t orgos_usb_get_hub_cached(uint32_t index) {
  orgos_usb_hub_cached_result_t r = {0};
  uint64_t v[7] = {0};
  static const uint64_t limits[] = {
      3, 4, UINT64_MAX, UINT64_MAX, UINT32_MAX, 65535, 65535};
  unsigned char request[8] = {0};
  observation_put32(request, index);
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_HUB_CACHED,
      request, sizeof(request), v, limits, 7, 19, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.index = v[0];
  r.info.port = v[1];
  r.info.sequence = v[2];
  r.info.observed_us = v[3];
  r.info.epoch = v[4];
  r.info.status = v[5];
  r.info.change = v[6];
  if (r.info.index != index)
    return (orgos_usb_hub_cached_result_t){.call = observation_bad()};
  if (!r.info.sequence || r.info.port != index + 1)
    return (orgos_usb_hub_cached_result_t){.call = observation_bad()};
  return r;
}

orgos_usb_history_result_t orgos_usb_get_history(void) {
  orgos_usb_history_result_t r = {0};
  uint64_t v[13] = {0};
  static const uint64_t limits[] = {
      UINT64_MAX, UINT64_MAX, 16, UINT64_MAX, 1, UINT32_MAX, UINT32_MAX,
      UINT32_MAX, UINT32_MAX, UINT32_MAX, 16, 255, 1};
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_HISTORY,
      NULL, 0, v, limits, 13, 3, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.oldest = v[0];
  r.info.latest = v[1];
  r.info.retained = v[2];
  r.info.displaced = v[3];
  r.info.exhausted = v[4];
  r.info.recorded = v[5];
  r.info.consumed = v[6];
  r.info.dropped = v[7];
  r.info.acknowledgements = v[8];
  r.info.errors = v[9];
  r.info.queued = v[10];
  r.info.last_error_port = v[11];
  r.info.failed = v[12];
  if ((r.info.retained && (!r.info.oldest || r.info.latest < r.info.oldest || r.info.latest - r.info.oldest + 1 != r.info.retained)) || (!r.info.retained && r.info.oldest) || (r.info.exhausted && r.info.retained))
    return (orgos_usb_history_result_t){.call = observation_bad()};
  return r;
}

orgos_usb_history_record_result_t orgos_usb_get_history_record(uint64_t sequence) {
  orgos_usb_history_record_result_t r = {0};
  uint64_t v[6] = {0};
  static const uint64_t limits[] = {
      UINT64_MAX, UINT64_MAX, UINT32_MAX, 255, 65535, 65535};
  unsigned char request[8] = {0};
  observation_put64(request, sequence);
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_HISTORY_RECORD,
      request, sizeof(request), v, limits, 6, 99, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.sequence = v[0];
  r.info.observed_us = v[1];
  r.info.epoch = v[2];
  r.info.port = v[3];
  r.info.status = v[4];
  r.info.change = v[5];
  if (r.info.sequence != sequence || !sequence)
    return (orgos_usb_history_record_result_t){.call = observation_bad()};
  return r;
}

orgos_usb_resources_result_t orgos_usb_get_resources(void) {
  orgos_usb_resources_result_t r = {0};
  uint64_t v[15] = {0};
  static const uint64_t limits[] = {
      UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX,
      UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX,
      UINT32_MAX, 1, 1, 1, 1};
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_RESOURCES,
      NULL, 0, v, limits, 15, 3, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.downstream_capacity = v[0];
  r.info.downstream_free = v[1];
  r.info.downstream_owned = v[2];
  r.info.assigned_slots = v[3];
  r.info.pending_slots = v[4];
  r.info.controller_pages = v[5];
  r.info.hub_pages = v[6];
  r.info.downstream_pages = v[7];
  r.info.waiter_capacity = v[8];
  r.info.active_waiters = v[9];
  r.info.completed_waiters = v[10];
  r.info.controller_running = v[11];
  r.info.command_outstanding = v[12];
  r.info.command_ring_failed = v[13];
  r.info.dispatch_failed = v[14];
  return r;
}

orgos_usb_resource_detail_result_t orgos_usb_get_resource_detail(void) {
  orgos_usb_resource_detail_result_t r = {0};
  uint64_t v[9] = {0};
  static const uint64_t limits[] = {
      UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX,
      UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX};
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_RESOURCE_DETAIL,
      NULL, 0, v, limits, 9, 3, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.command_waiters = v[0];
  r.info.hub_waiters = v[1];
  r.info.downstream_waiters = v[2];
  r.info.orphan_waiters = v[3];
  r.info.waiter_high_water = v[4];
  r.info.command_reserve = v[5];
  r.info.capacity_rejections = v[6];
  r.info.duplicate_rejections = v[7];
  r.info.invalid_rejections = v[8];
  return r;
}

orgos_usb_transfers_result_t orgos_usb_get_transfers(uint32_t generation) {
  orgos_usb_transfers_result_t r = {0};
  uint64_t v[23] = {0};
  static const uint64_t limits[] = {
      UINT32_MAX, 255, 255, 1, 1, 1, 1, 1, 255, 1, UINT32_MAX, 1, 7, 1, 1,
      1, 1, 1, 1, 255, 1, 7, 7};
  unsigned char request[8] = {0};
  observation_put32(request, generation);
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_TRANSFERS,
      request, sizeof(request), v, limits, 23, 27, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.generation = v[0];
  r.info.slot = v[1];
  r.info.active_waiters = v[2];
  r.info.quiesced = v[3];
  r.info.ep0_active = v[4];
  r.info.ep0_failed = v[5];
  r.info.ep0_submitted = v[6];
  r.info.ep0_complete = v[7];
  r.info.ep0_code = v[8];
  r.info.ep0_uncertain = v[9];
  r.info.ep0_late = v[10];
  r.info.ep0_state_valid = v[11];
  r.info.ep0_state = v[12];
  r.info.out_active = v[13];
  r.info.out_waiter_pending = v[14];
  r.info.in_started = v[15];
  r.info.in_pending = v[16];
  r.info.in_completed = v[17];
  r.info.in_failed = v[18];
  r.info.in_code = v[19];
  r.info.endpoint_states_valid = v[20];
  r.info.in_state = v[21];
  r.info.out_state = v[22];
  if (r.info.generation != generation || !generation)
    return (orgos_usb_transfers_result_t){.call = observation_bad()};
  if ((!r.info.ep0_state_valid && r.info.ep0_state) || (!r.info.endpoint_states_valid && (r.info.in_state || r.info.out_state)))
    return (orgos_usb_transfers_result_t){.call = observation_bad()};
  return r;
}

orgos_usb_midi_in_transport_result_t orgos_usb_get_midi_in_transport(uint32_t generation) {
  orgos_usb_midi_in_transport_result_t r = {0};
  uint64_t v[13] = {0};
  static const uint64_t limits[] = {UINT32_MAX, 255, 1, 1, 1, 16, 16, UINT32_MAX, UINT32_MAX, UINT64_MAX, UINT64_MAX, 255, 6};
  unsigned char request[8] = {0};
  observation_put32(request, generation);
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_MIDI_IN_TRANSPORT,
      request, sizeof(request), v, limits, 13, 27, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.generation = v[0];
  r.info.slot = v[1];
  r.info.started = v[2];
  r.info.failed = v[3];
  r.info.paused = v[4];
  r.info.queue_depth = v[5];
  r.info.queue_peak = v[6];
  r.info.pauses = v[7];
  r.info.ring_wraps = v[8];
  r.info.transfers = v[9];
  r.info.bytes = v[10];
  r.info.last_completion = v[11];
  r.info.last_arm_result = v[12];
  if (r.info.generation != generation || !generation)
    return (orgos_usb_midi_in_transport_result_t){.call = observation_bad()};
  return r;
}

orgos_usb_auto_ports_result_t orgos_usb_get_auto_ports(void) {
  orgos_usb_auto_ports_result_t r = {0};
  uint64_t v[13] = {0};
  static const uint64_t limits[] = {
      65535, 4, 1, UINT64_MAX, 65535, 4, 65535, 65535, 4, UINT32_MAX,
      UINT32_MAX, 1, 1};
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_AUTO_PORTS,
      NULL, 0, v, limits, 13, 3, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.pending = v[0];
  r.info.next_port = v[1];
  r.info.cached_valid = v[2];
  r.info.observed_us = v[3];
  r.info.observed_pending = v[4];
  r.info.observed_next = v[5];
  r.info.eligible = v[6];
  r.info.record_ready = v[7];
  r.info.selected = v[8];
  r.info.free_contexts = v[9];
  r.info.waiter_headroom = v[10];
  r.info.resources_ready = v[11];
  r.info.would_admit = v[12];
  if (!r.info.cached_valid && (r.info.observed_us || r.info.observed_pending || r.info.observed_next || r.info.eligible || r.info.record_ready || r.info.selected || r.info.free_contexts || r.info.waiter_headroom || r.info.resources_ready || r.info.would_admit))
    return (orgos_usb_auto_ports_result_t){.call = observation_bad()};
  return r;
}

orgos_usb_auto_port_result_t orgos_usb_get_auto_port(uint32_t index) {
  orgos_usb_auto_port_result_t r = {0};
  uint64_t v[12] = {0};
  static const uint64_t limits[] = {
      3, 4, 1, UINT32_MAX, 1, UINT32_MAX, UINT64_MAX, 16, 65535, 65535,
      UINT32_MAX, 255};
  unsigned char request[8] = {0};
  observation_put32(request, index);
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_AUTO_PORT,
      request, sizeof(request), v, limits, 12, 3, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.index = v[0];
  r.info.port = v[1];
  r.info.pending = v[2];
  r.info.epoch = v[3];
  r.info.cached_valid = v[4];
  r.info.observed_epoch = v[5];
  r.info.observed_us = v[6];
  r.info.result = v[7];
  r.info.status = v[8];
  r.info.change = v[9];
  r.info.generation = v[10];
  r.info.slot = v[11];
  if (r.info.index != index)
    return (orgos_usb_auto_port_result_t){.call = observation_bad()};
  if (r.info.port != index + 1 || (!r.info.cached_valid && (r.info.observed_epoch || r.info.observed_us || r.info.result || r.info.status || r.info.change || r.info.generation || r.info.slot)))
    return (orgos_usb_auto_port_result_t){.call = observation_bad()};
  return r;
}

orgos_usb_recovery_result_t orgos_usb_get_recovery(uint32_t generation) {
  orgos_usb_recovery_result_t r = {0};
  uint64_t v[9] = {0};
  static const uint64_t limits[] = {UINT32_MAX, 12, 255, 1, 1, 255, 1, 7, UINT32_MAX};
  unsigned char request[8] = {0};
  observation_put32(request, generation);
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_RECOVERY,
      request, sizeof(request), v, limits, 9, 11, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.generation = v[0];
  r.info.result = v[1];
  r.info.slot = v[2];
  r.info.ep0_submitted = v[3];
  r.info.ep0_complete = v[4];
  r.info.ep0_code = v[5];
  r.info.ep0_state_valid = v[6];
  r.info.ep0_state = v[7];
  r.info.ep0_late = v[8];
  if (r.info.generation != generation || !generation)
    return (orgos_usb_recovery_result_t){.call = observation_bad()};
  if (!r.info.ep0_state_valid && r.info.ep0_state)
    return (orgos_usb_recovery_result_t){.call = observation_bad()};
  return r;
}

orgos_usb_lifecycle_result_t orgos_usb_get_lifecycle(uint32_t generation) {
  orgos_usb_lifecycle_result_t r = {0};
  uint64_t v[21] = {0};
  static const uint64_t limits[] = {UINT32_MAX, 10, 255, 255, 1, 1, 1, 1, 1, 1, 1, 3, 10, UINT32_MAX, UINT32_MAX, 1, 7, 255, 255, 255, UINT32_MAX};
  unsigned char request[8] = {0};
  observation_put32(request, generation);
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_LIFECYCLE,
      request, sizeof(request), v, limits, 21, 11, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.generation = v[0];
  r.info.next = v[1];
  r.info.slot = v[2];
  r.info.waiters = v[3];
  r.info.quiesced = v[4];
  r.info.disabled = v[5];
  r.info.cleaned = v[6];
  r.info.in_started = v[7];
  r.info.in_pending = v[8];
  r.info.in_completed = v[9];
  r.info.executor_valid = v[10];
  r.info.executor_state = v[11];
  r.info.last_action = v[12];
  r.info.steps = v[13];
  r.info.last_result = v[14];
  r.info.succeeded = v[15];
  r.info.fault = v[16];
  r.info.executor_slot = v[17];
  r.info.command_result = v[18];
  r.info.completion = v[19];
  r.info.observed_generation = v[20];
  if (r.info.generation != generation || !generation)
    return (orgos_usb_lifecycle_result_t){.call = observation_bad()};
  if (!r.info.executor_valid && (r.info.executor_state || r.info.last_action || r.info.steps || r.info.last_result || r.info.succeeded || r.info.fault || r.info.executor_slot || r.info.command_result || r.info.completion || r.info.observed_generation))
    return (orgos_usb_lifecycle_result_t){.call = observation_bad()};
  return r;
}


orgos_usb_hub_topology_result_t orgos_usb_get_hub_topology(void) {
  orgos_usb_hub_topology_result_t r = {0};
  uint64_t v[6] = {0};
  static const uint64_t limits[] = {255, 255, 127, 255, 255, 1};
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_HUB_TOPOLOGY,
      NULL, 0, v, limits, 6, 3, &r.result);
  if (r.call.status || r.result != OBS_PRESENT)
    return r;
  if (!v[0] || !v[1] || !v[2])
    return (orgos_usb_hub_topology_result_t){.call=observation_bad()};
  r.info = (orgos_usb_hub_topology_t){v[0],v[1],v[2],v[3],v[4],v[5]};
  return r;
}

orgos_usb_request_target_result_t orgos_usb_get_request_target(uint32_t port) {
  orgos_usb_request_target_result_t r = {0};
  unsigned char request[8] = {0};
  observation_put32(request, port);
  uint64_t v[6] = {0};
  static const uint64_t limits[] = {4, UINT32_MAX, 4, UINT64_MAX, UINT32_MAX, 1};
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_REQUEST_TARGET,
      request, sizeof(request), v, limits, 6, 3, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  if (v[0] != port || !port || (v[2] == 4 && (v[3] || v[4])) ||
      (v[2] < 4 && !v[3]))
    return (orgos_usb_request_target_result_t){.call=observation_bad()};
  r.info = (orgos_usb_request_target_t){.port=port, .epoch=(uint32_t)v[1],
    .index=(uint32_t)v[2], .incarnation=v[3], .generation=(uint32_t)v[4],
    .available=v[5] != 0};
  return r;
}
static orgos_usb_request_submit_result_t submit_request(uint64_t operation,
    const orgos_usb_request_target_t *target) {
  if (!target) return (orgos_usb_request_submit_result_t){
    .call={SYSCALL_EINVAL, false}};
  orgos_usb_request_submit_result_t r = {0};
  unsigned char request[32] = {0};
  observation_put32(request, target->port);
  observation_put32(request + 4, target->epoch);
  observation_put32(request + 8, target->generation);
  observation_put32(request + 12, target->index);
  observation_put64(request + 16, target->incarnation);
  uint64_t v[4] = {0};
  static const uint64_t limits[] = {4, UINT64_MAX, 4, 7};
  r.call = observation_call(IPC_ENDPOINT_USB, operation, request, sizeof(request),
      v, limits, 4, 3, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  if (v[2] != target->port || !v[2] ||
      (v[0] == IPC_USB_REQUEST_ACCEPTED ? !v[1] || v[3] : v[1] != 0))
    return (orgos_usb_request_submit_result_t){.call=observation_bad()};
  r.admission=(uint32_t)v[0];r.id=v[1];r.port=(uint32_t)v[2];r.reason=(uint32_t)v[3];
  return r;
}

orgos_usb_request_submit_result_t orgos_usb_request_enumeration(
    const orgos_usb_request_target_t *target) {
  return submit_request(IPC_USB_REQUEST_ENUMERATE, target);
}

orgos_usb_request_submit_result_t orgos_usb_request_recovery(
    const orgos_usb_request_target_t *target) {
  return submit_request(IPC_USB_REQUEST_RECOVER, target);
}

orgos_usb_request_submit_result_t orgos_usb_request_hub_refresh(
    const orgos_usb_request_target_t *target) {
  return submit_request(IPC_USB_REQUEST_HUB_REFRESH, target);
}

orgos_usb_request_submit_result_t orgos_usb_request_lifecycle_refresh(
    const orgos_usb_request_target_t *target) {
  return submit_request(IPC_USB_REQUEST_LIFECYCLE_REFRESH, target);
}

static orgos_usb_request_info_result_t inspect_request(uint32_t port, uint64_t id,
    bool discover) {
  orgos_usb_request_info_result_t r = {0};
  unsigned char request[16] = {0};
  observation_put32(request, port);observation_put64(request + 8, id);
  uint64_t v[31] = {0};
  static const uint64_t limits[] = {
    UINT64_MAX, 4, 4, 6, 12, 1, UINT64_MAX, UINT32_MAX, 4, UINT64_MAX, UINT32_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX, 1, 1, UINT32_MAX, UINT32_MAX, UINT32_MAX, 4, UINT64_MAX, UINT32_MAX, UINT64_MAX, 65535, 65535, UINT32_MAX, 65535, 65535, 3};
  r.call = observation_call(IPC_ENDPOINT_USB, discover ? IPC_USB_REQUEST_DISCOVER :
      IPC_USB_REQUEST_INSPECT, request, discover ? 8 : 16, v, limits, 31, discover ? 19 : 99, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.id = v[0];
  r.info.port = v[1];
  r.info.operation = v[2];
  r.info.state = v[3];
  r.info.outcome = v[4];
  r.info.requester_context = v[5];
  r.info.requester_instance = v[6];
  r.info.expected_epoch = v[7];
  r.info.expected_index = v[8];
  r.info.expected_incarnation = v[9];
  r.info.expected_generation = v[10];
  r.info.queued_us = v[11];
  r.info.started_us = v[12];
  r.info.finished_us = v[13];
  r.info.replacements = v[14];
  r.info.unacknowledged_displacements = v[15];
  r.info.acknowledged = v[16];
  r.info.owner_entered = v[17];
  r.info.subsystem_result = v[18];
  r.info.detail = v[19];
  r.info.progress = v[20];
  r.info.observed_index = v[21];
  r.info.observed_incarnation = v[22];
  r.info.observed_generation = v[23];
  r.info.observation_us = v[24];
  r.info.status = v[25];
  r.info.change = v[26];
  r.info.notification_sequence = v[27];
  r.info.notification_status = v[28];
  r.info.notification_change = v[29];
  r.info.connection_owner = v[30];
  const orgos_usb_request_info_t *i = &r.info;
  if (!i->id || (!discover && i->id != id) || i->port != port || !port ||
      !i->operation || !i->state || !i->requester_instance ||
      (i->expected_index == 4 && (i->expected_incarnation || i->expected_generation)) ||
      (i->expected_index < 4 && !i->expected_incarnation) ||
      (i->observed_index == 4 && (i->observed_incarnation || i->observed_generation)) ||
      (i->observed_index < 4 && !i->observed_incarnation) ||
      (i->progress & ~(uint64_t)IPC_USB_REQUEST_PROGRESS_MASK) ||
      (i->progress >> IPC_USB_REQUEST_STAGE_SHIFT) > 10 ||
      (i->state <= IPC_USB_REQUEST_RUNNING && (i->outcome || i->acknowledged || i->finished_us)) ||
      (!(i->progress & IPC_USB_REQUEST_OBSERVATION_VALID) &&
       (i->observation_us || i->status || i->change || i->notification_sequence ||
        i->notification_status || i->notification_change || i->connection_owner)))
    return (orgos_usb_request_info_result_t){.call=observation_bad()};
  return r;
}
orgos_usb_request_info_result_t orgos_usb_inspect_request(uint32_t port, uint64_t id) {
  return inspect_request(port, id, false);
}
orgos_usb_request_info_result_t orgos_usb_discover_request(uint32_t port) {
  return inspect_request(port, 0, true);
}
orgos_usb_request_ack_result_t orgos_usb_acknowledge_request(uint32_t port, uint64_t id) {
  orgos_usb_request_ack_result_t r = {0};
  unsigned char request[16] = {0};
  observation_put32(request, port);observation_put64(request + 8, id);
  uint64_t v[3] = {0};
  static const uint64_t limits[] = {2, UINT64_MAX, 4};
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_REQUEST_ACKNOWLEDGE,
      request, sizeof(request), v, limits, 3, 99, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  if (!id || v[1] != id || v[2] != port || !port)
    return (orgos_usb_request_ack_result_t){.call=observation_bad()};
  r.outcome=(uint32_t)v[0];r.id=v[1];r.port=(uint32_t)v[2];return r;
}
orgos_usb_request_timing_result_t orgos_usb_get_request_timing(uint32_t port, uint64_t id) {
  orgos_usb_request_timing_result_t r = {0};
  unsigned char request[16] = {0};
  observation_put32(request, port);observation_put64(request + 8, id);
  uint64_t v[9] = {0};
  static const uint64_t limits[] = {UINT64_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX,
    UINT64_MAX, 1, UINT64_MAX, UINT64_MAX, 1};
  r.call = observation_call(IPC_ENDPOINT_USB, IPC_USB_REQUEST_TIMING,
      request, sizeof(request), v, limits, 9, 99, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  if (!id || v[0] != id || (!v[5] && v[4]) || (!v[8] && v[6]))
    return (orgos_usb_request_timing_result_t){.call=observation_bad()};
  r.info = (orgos_usb_request_timing_t){v[0],v[1],v[2],v[3],v[4],v[5],v[6],v[7],v[8]};
  return r;
}
