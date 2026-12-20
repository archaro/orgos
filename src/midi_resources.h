#pragma once
#include "midi.h"
#include "instance_resources.h"
#include "midi_abi.h"

// Core-0 foreground, private trusted copied identities. Never publish a handle.
typedef struct {
  uint64_t id;
  uint32_t port;
  uint64_t duration_us;
} midi_resource_result_t;
typedef struct {
  uint64_t id, port, serial, generation, direction, cable;
  uint64_t root, hub, vendor, product, state;
  uint64_t native_status, current_serial, current_generation, current_binding;
  uint64_t retired_depth, queue_valid, queue_depth, queue_capacity, queue_peak;
  uint64_t data_lost, overflow, dropped, open_us, inspect_us;
  uint64_t retirement_accounting_valid, definition_retired_dropped;
  uint64_t definition_retirement_missed;
} midi_resource_info_t;
uint32_t midi_resource_status_code(midi_status_t value);
uint32_t midi_resources_open(unsigned int sender, uint32_t port,
    uint32_t serial, uint32_t generation, midi_resource_result_t *result);
uint32_t midi_resources_close(unsigned int sender, uint64_t id,
    midi_resource_result_t *result, bool *denied);
uint32_t midi_resources_inspect(unsigned int sender, uint64_t id, bool next,
    midi_resource_info_t *info, bool *denied);
// Protect definitions and retained original-generation input from EL1 removal.
bool midi_resources_definition_busy(unsigned int port, uint32_t serial);
void midi_resources_revoke(unsigned int context, uint64_t instance);
void midi_resources_step(void);
instance_reclaim_state_t midi_resources_status(unsigned int context,
    uint64_t instance);
// Session cleanup is owned here, before affected native permissions close.

typedef struct {
  uint64_t resource, port, serial, generation, cable, event_valid, type;
  uint64_t status, length, data0, data1, byte, retired, duration_us, retrieved_us;
} midi_public_event_t;
typedef struct {
  uint64_t id, resource, port, serial, generation, cable, state, native_status;
  uint64_t claim_present, accepted_total, accepted_saturated, staged, fragments;
  uint64_t last_result, last_accepted, duration_us, created_us, finished_us;
  uint64_t reclaim, terminating, termination, termination_status;
} midi_public_session_t;
typedef struct {
  uint64_t context, instance, resources, sessions, blocked, phase, result;
  uint64_t duration_us, attempts;
} midi_cleanup_info_t;
uint32_t midi_resources_read(unsigned int sender,uint64_t id,
    midi_public_event_t *event,bool *denied,bool *valid);
uint32_t midi_resources_write(unsigned int sender,uint64_t id,
    const midi_short_message_t *message,uint64_t *duration,bool *denied,bool *valid);
uint32_t midi_sessions_begin(unsigned int sender,uint64_t resource,
    uint64_t *id,uint64_t *duration,bool *denied);
uint32_t midi_sessions_payload(unsigned int sender,uint64_t id,
    const unsigned char *bytes,size_t count,size_t *accepted,
    midi_public_session_t *info,bool *denied,bool *valid);
uint32_t midi_sessions_finish(unsigned int sender,uint64_t id,bool cancel,
    midi_public_session_t *info,bool *denied,bool *valid);
uint32_t midi_sessions_inspect(unsigned int sender,uint64_t id,bool next,
    midi_public_session_t *info,bool *denied,bool *valid);
uint32_t midi_sessions_release(unsigned int sender,uint64_t id,bool *denied);
bool midi_resources_cleanup_info(unsigned int context,uint64_t instance,
    midi_cleanup_info_t *info);

// Restricted non-consuming whole-definition/device quiescence observation.
typedef struct {
  uint64_t resource, port, serial, generation, cable, direction;
  uint64_t native_status, ready, duration_us;
} midi_readiness_info_t;
uint32_t midi_resources_readiness(unsigned int sender, uint64_t id,
    midi_readiness_info_t *info, bool *denied, bool *valid);
