#include <orgos/midi.h>
#include "observation_internal.h"

orgos_midi_receiver_result_t orgos_midi_get_receiver(uint32_t generation) {
  orgos_midi_receiver_result_t r = {0};
  uint64_t v[12] = {0};
  static const uint64_t limits[] = {
      UINT32_MAX, 3, 255, 16, UINT64_MAX, UINT64_MAX, UINT64_MAX,
      UINT32_MAX, 64, 64, 1, UINT64_MAX};
  unsigned char request[8] = {0};
  observation_put32(request, generation);
  r.call = observation_call(IPC_ENDPOINT_MIDI, IPC_MIDI_RECEIVER,
      request, sizeof(request), v, limits, 12, 27, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.generation = v[0];
  r.info.state = v[1];
  r.info.slot = v[2];
  r.info.cables = v[3];
  r.info.transfers = v[4];
  r.info.events = v[5];
  r.info.rejected = v[6];
  r.info.staged = v[7];
  r.info.queue_depth = v[8];
  r.info.queue_peak = v[9];
  r.info.discard_unclaimed = v[10];
  r.info.unclaimed_dropped = v[11];
  if (r.info.generation != generation || !generation)
    return (orgos_midi_receiver_result_t){.call = observation_bad()};
  return r;
}

orgos_midi_input_result_t orgos_midi_get_input(uint32_t generation) {
  orgos_midi_input_result_t r = {0};
  uint64_t v[19] = {0};
  static const uint64_t limits[] = {
      UINT32_MAX, 16, 1, 1, 1, 65535, UINT64_MAX, UINT64_MAX, UINT64_MAX,
      UINT64_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX,
      UINT64_MAX, UINT64_MAX, 1024, 1024, 16};
  unsigned char request[8] = {0};
  observation_put32(request, generation);
  r.call = observation_call(IPC_ENDPOINT_MIDI, IPC_MIDI_INPUT,
      request, sizeof(request), v, limits, 19, 27, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.generation = v[0];
  r.info.cables = v[1];
  r.info.attached = v[2];
  r.info.lost = v[3];
  r.info.port_filtered = v[4];
  r.info.open_cables = v[5];
  r.info.unclaimed_packets = v[6];
  r.info.closed_events = v[7];
  r.info.packets = v[8];
  r.info.malformed = v[9];
  r.info.short_messages = v[10];
  r.info.sysex_begins = v[11];
  r.info.sysex_bytes = v[12];
  r.info.sysex_ends = v[13];
  r.info.sysex_aborts = v[14];
  r.info.fifo_losses = v[15];
  r.info.queue_depth = v[16];
  r.info.queue_peak = v[17];
  r.info.pending_aborts = v[18];
  if (r.info.generation != generation || !generation)
    return (orgos_midi_input_result_t){.call = observation_bad()};
  if (r.info.queue_depth > r.info.cables * 64 || r.info.queue_peak > r.info.cables * 64 || r.info.pending_aborts > r.info.cables || (r.info.open_cables >> r.info.cables))
    return (orgos_midi_input_result_t){.call = observation_bad()};
  return r;
}

orgos_midi_input_cable_result_t orgos_midi_get_input_cable(uint32_t generation, uint32_t cable) {
  orgos_midi_input_cable_result_t r = {0};
  uint64_t v[9] = {0};
  static const uint64_t limits[] = {
      UINT32_MAX, 15, 1, UINT64_MAX, UINT64_MAX, 64, 64, 1, 64};
  unsigned char request[16] = {0};
  observation_put32(request, generation);
  observation_put32(request+4, cable);
  r.call = observation_call(IPC_ENDPOINT_MIDI, IPC_MIDI_INPUT_CABLE,
      request, sizeof(request), v, limits, 9, 27, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.generation = v[0];
  r.info.cable = v[1];
  r.info.data_lost = v[2];
  r.info.overflow_packets = v[3];
  r.info.dropped_packets = v[4];
  r.info.queue_depth = v[5];
  r.info.queue_peak = v[6];
  r.info.pending_abort = v[7];
  r.info.capacity = v[8];
  if (r.info.generation != generation || !generation || r.info.cable != cable)
    return (orgos_midi_input_cable_result_t){.call = observation_bad()};
  if (r.info.capacity != 64 || r.info.queue_depth > r.info.queue_peak)
    return (orgos_midi_input_cable_result_t){.call = observation_bad()};
  return r;
}

orgos_midi_output_result_t orgos_midi_get_output(uint32_t generation) {
  orgos_midi_output_result_t r = {0};
  uint64_t v[21] = {0};
  static const uint64_t limits[] = {
      UINT32_MAX, 3, 255, 16, UINT64_MAX, UINT64_MAX, UINT64_MAX,
      UINT64_MAX, UINT64_MAX, 64, 64, 16, UINT32_MAX, 1, 15, 3, UINT64_MAX,
      UINT64_MAX, UINT64_MAX, UINT32_MAX, UINT64_MAX};
  unsigned char request[8] = {0};
  observation_put32(request, generation);
  r.call = observation_call(IPC_ENDPOINT_MIDI, IPC_MIDI_OUTPUT,
      request, sizeof(request), v, limits, 21, 27, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.generation = v[0];
  r.info.state = v[1];
  r.info.slot = v[2];
  r.info.cables = v[3];
  r.info.accepted = v[4];
  r.info.confirmed = v[5];
  r.info.transfers = v[6];
  r.info.failures = v[7];
  r.info.full_rejections = v[8];
  r.info.queue_depth = v[9];
  r.info.queue_peak = v[10];
  r.info.in_flight = v[11];
  r.info.last_error = v[12];
  r.info.sysex_active = v[13];
  r.info.sysex_cable = v[14];
  r.info.sysex_staged = v[15];
  r.info.sysex_started = v[16];
  r.info.sysex_completed = v[17];
  r.info.sysex_payload_bytes = v[18];
  r.info.sysex_fragments = v[19];
  r.info.sysex_cancelled = v[20];
  if (r.info.generation != generation || !generation)
    return (orgos_midi_output_result_t){.call = observation_bad()};
  return r;
}

orgos_midi_output_losses_result_t orgos_midi_get_output_losses(void) {
  orgos_midi_output_losses_result_t r = {0};
  uint64_t v[10] = {0};
  static const uint64_t limits[] = {
      UINT64_MAX, UINT64_MAX, UINT32_MAX, UINT32_MAX, 1, UINT32_MAX, 3,
      UINT32_MAX, UINT32_MAX, UINT32_MAX};
  r.call = observation_call(IPC_ENDPOINT_MIDI, IPC_MIDI_OUTPUT_LOSSES,
      NULL, 0, v, limits, 10, 3, &r.result);
  if (r.call.status || r.result != OBS_PRESENT) return r;
  r.info.not_submitted = v[0];
  r.info.submitted_unconfirmed = v[1];
  r.info.loss_events = v[2];
  r.info.invariant_violations = v[3];
  r.info.last_valid = v[4];
  r.info.last_generation = v[5];
  r.info.last_state = v[6];
  r.info.last_error = v[7];
  r.info.last_not_submitted = v[8];
  r.info.last_submitted_unconfirmed = v[9];
  if ((!r.info.last_valid && (r.info.last_generation || r.info.last_state || r.info.last_error || r.info.last_not_submitted || r.info.last_submitted_unconfirmed)) || (r.info.last_valid && !r.info.last_generation))
    return (orgos_midi_output_losses_result_t){.call = observation_bad()};
  return r;
}


orgos_midi_auto_result_t orgos_midi_get_auto_status(void) {
  orgos_midi_auto_result_t r = {0};
  uint64_t values[14] = {0};
  static const uint64_t limits[] = {1, UINT32_MAX, UINT32_MAX, UINT32_MAX,
    UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX,
    UINT32_MAX, UINT32_MAX, 4, 4};
  r.call = observation_call(IPC_ENDPOINT_MIDI, IPC_MIDI_AUTO_STATUS, NULL, 0,
      values, limits, 14, 3, &r.result);
  if (r.call.status || r.result != OBS_PRESENT)
    return r;
  r.info.enabled = values[0];
  r.info.attempts = values[1];
  r.info.input_started = values[2];
  r.info.input_skipped = values[3];
  r.info.input_failed = values[4];
  r.info.output_started = values[5];
  r.info.output_skipped = values[6];
  r.info.output_failed = values[7];
  r.info.input_retries = values[8];
  r.info.output_retries = values[9];
  r.info.input_terminal = values[10];
  r.info.output_terminal = values[11];
  r.info.input_pending = values[12];
  r.info.output_pending = values[13];
  return r;
}

orgos_midi_auto_set_result_t orgos_midi_set_auto_enabled(bool enabled) {
  orgos_midi_auto_set_result_t r = {0};
  unsigned char request[8] = {0};
  observation_put32(request, enabled ? 1 : 0);
  uint64_t value[2] = {0};
  static const uint64_t limits[] = {1, UINT64_MAX};
  r.call = observation_call(IPC_ENDPOINT_MIDI, IPC_MIDI_SET_AUTO_ENABLED,
      request, sizeof(request), value, limits, 2, 3, &r.result);
  if (r.call.status || r.result != OBS_PRESENT)
    return r;
  if (value[0] != (enabled ? 1U : 0U))
    return (orgos_midi_auto_set_result_t){.call=observation_bad()};
  r.enabled = value[0] != 0;
  r.owner_us = value[1];
  return r;
}

orgos_midi_auto_detail_result_t orgos_midi_get_auto_detail(void) {
  orgos_midi_auto_detail_result_t r = {0};
  uint64_t value[1] = {0};
  static const uint64_t limits[] = {UINT32_MAX};
  r.call = observation_call(IPC_ENDPOINT_MIDI, IPC_MIDI_AUTO_DETAIL, NULL, 0,
      value, limits, 1, 3, &r.result);
  if (!r.call.status && r.result == OBS_PRESENT)
    r.last_generation = (uint32_t)value[0];
  return r;
}
