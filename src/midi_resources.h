#pragma once
#include "midi.h"
#include "instance_resources.h"
#include "process_ref.h"
typedef enum {
  MIDI_RESOURCE_OK,
  MIDI_RESOURCE_EMPTY,
  MIDI_RESOURCE_NOT_OPEN,
  MIDI_RESOURCE_DISCONNECTED,
  MIDI_RESOURCE_BUSY,
  MIDI_RESOURCE_QUEUE_FULL,
  MIDI_RESOURCE_FAILED,
  MIDI_RESOURCE_INVALID_ARGUMENT,
  MIDI_RESOURCE_NOT_DEFINED,
  MIDI_RESOURCE_AMBIGUOUS,
  MIDI_RESOURCE_DATA_LOST,
  MIDI_RESOURCE_STALE,
  MIDI_RESOURCE_TABLE_FULL,
  MIDI_RESOURCE_INSTANCE_FULL,
  MIDI_RESOURCE_ID_EXHAUSTED,
  MIDI_RESOURCE_CLEANUP_PENDING,
  MIDI_RESOURCE_CLEANUP_BLOCKED,
  MIDI_RESOURCE_UNBOUND
} midi_resource_status_t;
typedef enum {
  MIDI_RESOURCE_STATE_NONE,
  MIDI_RESOURCE_STATE_ACTIVE,
  MIDI_RESOURCE_STATE_PENDING,
  MIDI_RESOURCE_STATE_BLOCKED
} midi_resource_state_t;
typedef enum {
  MIDI_SESSION_NONE,
  MIDI_SESSION_ACTIVE,
  MIDI_SESSION_END_PENDING,
  MIDI_SESSION_CANCEL_PENDING,
  MIDI_SESSION_ENDED,
  MIDI_SESSION_CANCELLED,
  MIDI_SESSION_BLOCKED
} midi_session_state_t;
typedef enum {
  MIDI_SESSION_TERMINATION_NONE,
  MIDI_SESSION_TERMINATION_END,
  MIDI_SESSION_TERMINATION_CANCEL_STAGING,
  MIDI_SESSION_TERMINATION_CANCEL_EOX,
  MIDI_SESSION_TERMINATION_CANCEL_OFFLINE,
  MIDI_SESSION_TERMINATION_CLAIM_ABSENT
} midi_session_termination_t;
#define MIDI_RESOURCE_CAPACITY 64U
#define MIDI_RESOURCE_INSTANCE_CAPACITY 32U
#define MIDI_SESSION_CAPACITY 64U
#define MIDI_SESSION_INSTANCE_CAPACITY 32U

// Core-0 foreground, private trusted copied identities. Never publish a handle.
typedef struct {
  uint64_t id;
  uint32_t port;
  uint64_t duration_us;
} midi_resource_result_t;
typedef struct {
  uint64_t id, port, serial, generation, cable;
  midi_port_direction_t direction;
  uint64_t root, hub, vendor, product;
  midi_resource_state_t state;
  midi_resource_status_t native_status;
  uint64_t current_serial, current_generation;
  midi_port_state_t current_binding;
  uint64_t retired_depth, queue_valid, queue_depth, queue_capacity, queue_peak;
  uint64_t data_lost, overflow, dropped, open_us, inspect_us;
  uint64_t retirement_accounting_valid, definition_retired_dropped;
  uint64_t definition_retirement_missed;
} midi_resource_info_t;
midi_resource_status_t midi_resource_from_status(midi_status_t value);
midi_resource_status_t midi_resources_open(unsigned int sender, uint32_t port,
    uint32_t serial, uint32_t generation, midi_resource_result_t *result);
midi_resource_status_t midi_resources_close(unsigned int sender, uint64_t id,
    midi_resource_result_t *result, bool *denied);
midi_resource_status_t midi_resources_inspect(unsigned int sender, uint64_t id, bool next,
    midi_resource_info_t *info, bool *denied);
void midi_resources_revoke(unsigned int context, uint64_t instance);
void midi_resources_step(void);
instance_reclaim_state_t midi_resources_status(unsigned int context,
    uint64_t instance);
// Session cleanup is owned here, before affected native permissions close.

typedef struct {
  uint64_t resource, port, serial, generation, cable, event_valid;
  midi_stream_event_type_t type;
  uint64_t status, length, data0, data1, byte, retired, duration_us, retrieved_us;
} midi_public_event_t;
typedef struct {
  uint64_t id, resource, port, serial, generation, cable;
  midi_session_state_t state;
  midi_resource_status_t native_status;
  uint64_t claim_present, accepted_total, accepted_saturated, staged, fragments;
  midi_resource_status_t last_result;
  uint64_t last_accepted, duration_us, created_us, finished_us;
  uint64_t reclaim, terminating;
  midi_session_termination_t termination;
  midi_resource_status_t termination_status;
} midi_public_session_t;
typedef struct {
  uint64_t context, instance, resources, sessions, blocked, phase;
  midi_resource_status_t result;
  uint64_t duration_us, attempts;
} midi_cleanup_info_t;
midi_resource_status_t midi_resources_read(unsigned int sender,uint64_t id,
    midi_public_event_t *event,bool *denied,bool *valid);
midi_resource_status_t midi_resources_write(unsigned int sender,uint64_t id,
    const midi_short_message_t *message,uint64_t *duration,bool *denied,bool *valid);
midi_resource_status_t midi_sessions_begin(unsigned int sender,uint64_t resource,
    uint64_t *id,uint64_t *duration,bool *denied);
midi_resource_status_t midi_sessions_payload(unsigned int sender,uint64_t id,
    const unsigned char *bytes,size_t count,size_t *accepted,
    midi_public_session_t *info,bool *denied,bool *valid);
midi_resource_status_t midi_sessions_finish(unsigned int sender,uint64_t id,bool cancel,
    midi_public_session_t *info,bool *denied,bool *valid);
midi_resource_status_t midi_sessions_inspect(unsigned int sender,uint64_t id,bool next,
    midi_public_session_t *info,bool *denied,bool *valid);
midi_resource_status_t midi_sessions_release(unsigned int sender,uint64_t id,bool *denied);
bool midi_resources_cleanup_info(unsigned int context,uint64_t instance,
    midi_cleanup_info_t *info);

// Restricted non-consuming whole-definition/device quiescence observation.
typedef struct {
  uint64_t resource, port, serial, generation, cable;
  midi_port_direction_t direction;
  midi_resource_status_t native_status;
  uint64_t ready, duration_us;
} midi_readiness_info_t;
midi_resource_status_t midi_resources_readiness(unsigned int sender, uint64_t id,
    midi_readiness_info_t *info, bool *denied, bool *valid);
// Trusted bounded wait boundary. IDs never reuse; each resource's native handle
// is immutable until release. Neither operation exposes a token or advances I/O.
int64_t midi_resources_wait_enrol(process_ref_t process,uint64_t id);
void midi_resources_wait_ready(process_ref_t process,uint64_t id,bool *ready,bool *failed);
