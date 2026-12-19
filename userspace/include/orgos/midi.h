#pragma once
#include <midi_abi.h>

#include <orgos/observation.h>

typedef struct {
  uint64_t generation;
  uint64_t state;
  uint64_t slot;
  uint64_t cables;
  uint64_t transfers;
  uint64_t events;
  uint64_t rejected;
  uint64_t staged;
  uint64_t queue_depth;
  uint64_t queue_peak;
  uint64_t discard_unclaimed;
  uint64_t unclaimed_dropped;
} orgos_midi_receiver_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_midi_receiver_t info;
} orgos_midi_receiver_result_t;
orgos_midi_receiver_result_t orgos_midi_get_receiver(uint32_t generation);

typedef struct {
  uint64_t generation;
  uint64_t cables;
  uint64_t attached;
  uint64_t lost;
  uint64_t port_filtered;
  uint64_t open_cables;
  uint64_t unclaimed_packets;
  uint64_t closed_events;
  uint64_t packets;
  uint64_t malformed;
  uint64_t short_messages;
  uint64_t sysex_begins;
  uint64_t sysex_bytes;
  uint64_t sysex_ends;
  uint64_t sysex_aborts;
  uint64_t fifo_losses;
  uint64_t queue_depth;
  uint64_t queue_peak;
  uint64_t pending_aborts;
} orgos_midi_input_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_midi_input_t info;
} orgos_midi_input_result_t;
orgos_midi_input_result_t orgos_midi_get_input(uint32_t generation);

typedef struct {
  uint64_t generation;
  uint64_t cable;
  uint64_t data_lost;
  uint64_t overflow_packets;
  uint64_t dropped_packets;
  uint64_t queue_depth;
  uint64_t queue_peak;
  uint64_t pending_abort;
  uint64_t capacity;
} orgos_midi_input_cable_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_midi_input_cable_t info;
} orgos_midi_input_cable_result_t;
orgos_midi_input_cable_result_t orgos_midi_get_input_cable(uint32_t generation, uint32_t cable);

typedef struct {
  uint64_t generation;
  uint64_t state;
  uint64_t slot;
  uint64_t cables;
  uint64_t accepted;
  uint64_t confirmed;
  uint64_t transfers;
  uint64_t failures;
  uint64_t full_rejections;
  uint64_t queue_depth;
  uint64_t queue_peak;
  uint64_t in_flight;
  uint64_t last_error;
  uint64_t sysex_active;
  uint64_t sysex_cable;
  uint64_t sysex_staged;
  uint64_t sysex_started;
  uint64_t sysex_completed;
  uint64_t sysex_payload_bytes;
  uint64_t sysex_fragments;
  uint64_t sysex_cancelled;
} orgos_midi_output_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_midi_output_t info;
} orgos_midi_output_result_t;
orgos_midi_output_result_t orgos_midi_get_output(uint32_t generation);

typedef struct {
  uint64_t not_submitted;
  uint64_t submitted_unconfirmed;
  uint64_t loss_events;
  uint64_t invariant_violations;
  uint64_t last_valid;
  uint64_t last_generation;
  uint64_t last_state;
  uint64_t last_error;
  uint64_t last_not_submitted;
  uint64_t last_submitted_unconfirmed;
} orgos_midi_output_losses_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_midi_output_losses_t info;
} orgos_midi_output_losses_result_t;
orgos_midi_output_losses_result_t orgos_midi_get_output_losses(void);
