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

// Aggregate current-boot attachment policy; no device ownership identity.
typedef struct {
  uint64_t enabled;
  uint64_t attempts;
  uint64_t input_started;
  uint64_t input_skipped;
  uint64_t input_failed;
  uint64_t output_started;
  uint64_t output_skipped;
  uint64_t output_failed;
  uint64_t input_retries;
  uint64_t output_retries;
  uint64_t input_terminal;
  uint64_t output_terminal;
  uint64_t input_pending;
  uint64_t output_pending;
} orgos_midi_auto_info_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_midi_auto_info_t info;
} orgos_midi_auto_result_t;
orgos_midi_auto_result_t orgos_midi_get_auto_status(void);
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  bool enabled;
  uint64_t owner_us;
} orgos_midi_auto_set_result_t;
orgos_midi_auto_set_result_t orgos_midi_set_auto_enabled(bool enabled);
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  uint32_t last_generation;
} orgos_midi_auto_detail_result_t;
orgos_midi_auto_detail_result_t orgos_midi_get_auto_detail(void);

// Public definitions and resources. No native handle/token crosses this API.
typedef struct {
  uint32_t root, hub, vendor, product, cable, direction;
} orgos_midi_key_t;
typedef struct {
  uint64_t id, serial, direction, root, hub, vendor, product, cable;
  uint64_t binding, generation, bound, pending_changes, changes_dropped;
  uint64_t change_capacity, duration_us;
} orgos_midi_definition_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  bool valid;
  orgos_midi_definition_t info;
} orgos_midi_definition_result_t;
orgos_midi_definition_result_t orgos_midi_definition_next(uint32_t after);
orgos_midi_definition_result_t orgos_midi_definition_get(uint32_t id,
    uint32_t expected_serial);
orgos_midi_definition_result_t orgos_midi_define(uint32_t id,
    uint32_t expected_serial, const orgos_midi_key_t *key);
orgos_midi_definition_result_t orgos_midi_bind(uint32_t id,
    uint32_t expected_serial, uint32_t generation, uint32_t cable,
    uint32_t direction);
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  bool valid;
  uint64_t id, port, serial, duration_us;
} orgos_midi_mutation_result_t;
orgos_midi_mutation_result_t orgos_midi_remove(uint32_t id, uint32_t serial);
orgos_midi_mutation_result_t orgos_midi_open(uint32_t id, uint32_t serial,
    uint32_t generation);
orgos_midi_mutation_result_t orgos_midi_close(uint64_t resource);

typedef struct {
  uint64_t id, port, serial, generation, direction, cable;
  uint64_t root, hub, vendor, product, state;
  uint64_t native_status, current_serial, current_generation, current_binding;
  uint64_t retired_depth, queue_valid, queue_depth, queue_capacity, queue_peak;
  uint64_t data_lost, overflow, dropped, open_us, inspect_us;
  uint64_t retirement_accounting_valid, definition_retired_dropped;
  uint64_t definition_retirement_missed;
} orgos_midi_resource_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  bool valid;
  orgos_midi_resource_t info;
} orgos_midi_resource_result_t;
orgos_midi_resource_result_t orgos_midi_resource_next(uint64_t after);
orgos_midi_resource_result_t orgos_midi_resource_get(uint64_t id);
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  bool valid;
  uint64_t port, previous, current, previous_generation, current_generation;
} orgos_midi_change_result_t;
// Restricted shared dequeue. Ordinary binding observation is definition_get.
orgos_midi_change_result_t orgos_midi_change_dequeue(uint32_t id, uint32_t serial);

// Consuming I/O and sessions: transport success is not external delivery.
typedef struct {
  uint64_t resource, port, serial, generation, cable, event_valid, type;
  uint64_t status, length, data0, data1, byte, retired, duration_us, retrieved_us;
} orgos_midi_event_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  bool valid;
  orgos_midi_event_t info;
} orgos_midi_event_result_t;
orgos_midi_event_result_t orgos_midi_read(uint64_t resource);
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  bool valid;
  uint64_t id, resource, duration_us;
  bool accepted;
} orgos_midi_io_result_t;
orgos_midi_io_result_t orgos_midi_write(uint64_t resource,uint8_t status,
    uint8_t length,uint8_t data0,uint8_t data1);
orgos_midi_io_result_t orgos_midi_sysex_begin(uint64_t resource);
orgos_midi_io_result_t orgos_midi_session_release(uint64_t session);
typedef struct {
  uint64_t id, resource, port, serial, generation, cable, state, native_status;
  uint64_t claim_present, accepted_total, accepted_saturated, staged, fragments;
  uint64_t last_result, last_accepted, duration_us, created_us, finished_us;
  uint64_t reclaim, terminating, termination, termination_status;
} orgos_midi_session_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  bool valid;
  orgos_midi_session_t info;
} orgos_midi_session_result_t;
orgos_midi_session_result_t orgos_midi_sysex_end(uint64_t session);
orgos_midi_session_result_t orgos_midi_sysex_cancel(uint64_t session);
orgos_midi_session_result_t orgos_midi_session_get(uint64_t session);
orgos_midi_session_result_t orgos_midi_session_next(uint64_t after);
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  bool valid;
  uint64_t session, accepted, state, native_status, duration_us;
} orgos_midi_payload_result_t;
// Maximum 240 bytes, validate all first. Never automatically retry a prefix.
orgos_midi_payload_result_t orgos_midi_sysex_payload(uint64_t session,
    const uint8_t *bytes,size_t count);
typedef struct {
  uint64_t context, instance, resources, sessions, blocked, phase, result;
  uint64_t duration_us, attempts;
} orgos_midi_cleanup_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  bool valid;
  orgos_midi_cleanup_t info;
} orgos_midi_cleanup_result_t;
orgos_midi_cleanup_result_t orgos_midi_cleanup(uint32_t context,uint64_t instance);

// Requires memory-observe in addition to exact resource ownership.
typedef struct {
  uint64_t resource, port, serial, generation, cable, direction;
  uint64_t native_status, ready, duration_us;
} orgos_midi_readiness_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  bool valid;
  orgos_midi_readiness_t info;
} orgos_midi_readiness_result_t;
orgos_midi_readiness_result_t orgos_midi_resource_readiness(uint64_t resource);
