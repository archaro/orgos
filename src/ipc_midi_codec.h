#pragma once
#include "midi_resources.h"
#include "midi_abi.h"

_Static_assert(MIDI_RESOURCE_CAPACITY==IPC_MIDI_RESOURCE_CAPACITY &&
    MIDI_RESOURCE_INSTANCE_CAPACITY==IPC_MIDI_INSTANCE_CAPACITY &&
    MIDI_SESSION_CAPACITY==IPC_MIDI_SESSION_CAPACITY &&
    MIDI_SESSION_INSTANCE_CAPACITY==IPC_MIDI_SESSION_INSTANCE_CAPACITY,
    "Native pools fit public resource limits");

static inline uint64_t ipc_midi_resource_code(midi_resource_status_t value) {
  switch (value) {
    case MIDI_RESOURCE_OK: return IPC_MIDI_OK;
    case MIDI_RESOURCE_EMPTY: return IPC_MIDI_EMPTY;
    case MIDI_RESOURCE_NOT_OPEN: return IPC_MIDI_NOT_OPEN;
    case MIDI_RESOURCE_DISCONNECTED: return IPC_MIDI_DISCONNECTED;
    case MIDI_RESOURCE_BUSY: return IPC_MIDI_BUSY;
    case MIDI_RESOURCE_QUEUE_FULL: return IPC_MIDI_QUEUE_FULL;
    case MIDI_RESOURCE_FAILED: return IPC_MIDI_FAILED;
    case MIDI_RESOURCE_INVALID_ARGUMENT: return IPC_MIDI_INVALID_ARGUMENT;
    case MIDI_RESOURCE_NOT_DEFINED: return IPC_MIDI_NOT_DEFINED;
    case MIDI_RESOURCE_AMBIGUOUS: return IPC_MIDI_AMBIGUOUS;
    case MIDI_RESOURCE_DATA_LOST: return IPC_MIDI_DATA_LOST;
    case MIDI_RESOURCE_STALE: return IPC_MIDI_STALE;
    case MIDI_RESOURCE_TABLE_FULL: return IPC_MIDI_TABLE_FULL;
    case MIDI_RESOURCE_INSTANCE_FULL: return IPC_MIDI_INSTANCE_FULL;
    case MIDI_RESOURCE_ID_EXHAUSTED: return IPC_MIDI_ID_EXHAUSTED;
    case MIDI_RESOURCE_CLEANUP_PENDING: return IPC_MIDI_CLEANUP_PENDING;
    case MIDI_RESOURCE_CLEANUP_BLOCKED: return IPC_MIDI_CLEANUP_BLOCKED;
    case MIDI_RESOURCE_UNBOUND: return IPC_MIDI_UNBOUND;
  }
  return IPC_MIDI_FAILED;
}
static inline uint64_t ipc_midi_resource_state_code(midi_resource_state_t value) {
  switch (value) {
    case MIDI_RESOURCE_STATE_NONE: return 0;
    case MIDI_RESOURCE_STATE_ACTIVE: return IPC_MIDI_RESOURCE_ACTIVE;
    case MIDI_RESOURCE_STATE_PENDING: return IPC_MIDI_RESOURCE_PENDING;
    case MIDI_RESOURCE_STATE_BLOCKED: return IPC_MIDI_RESOURCE_BLOCKED;
  }
  return UINT64_MAX;
}
static inline uint64_t ipc_midi_session_code(midi_session_state_t value) {
  switch (value) {
    case MIDI_SESSION_NONE: return 0;
    case MIDI_SESSION_ACTIVE: return IPC_MIDI_SESSION_ACTIVE;
    case MIDI_SESSION_END_PENDING: return IPC_MIDI_SESSION_END_PENDING;
    case MIDI_SESSION_CANCEL_PENDING: return IPC_MIDI_SESSION_CANCEL_PENDING;
    case MIDI_SESSION_ENDED: return IPC_MIDI_SESSION_ENDED;
    case MIDI_SESSION_CANCELLED: return IPC_MIDI_SESSION_CANCELLED;
    case MIDI_SESSION_BLOCKED: return IPC_MIDI_SESSION_BLOCKED;
  }
  return UINT64_MAX;
}
static inline uint64_t ipc_midi_termination_code(midi_session_termination_t value) {
  switch (value) {
    case MIDI_SESSION_TERMINATION_NONE: return IPC_MIDI_TERMINATION_NONE;
    case MIDI_SESSION_TERMINATION_END: return IPC_MIDI_TERMINATION_END;
    case MIDI_SESSION_TERMINATION_CANCEL_STAGING: return IPC_MIDI_TERMINATION_CANCEL_STAGING;
    case MIDI_SESSION_TERMINATION_CANCEL_EOX: return IPC_MIDI_TERMINATION_CANCEL_EOX;
    case MIDI_SESSION_TERMINATION_CANCEL_OFFLINE: return IPC_MIDI_TERMINATION_CANCEL_OFFLINE;
    case MIDI_SESSION_TERMINATION_CLAIM_ABSENT: return IPC_MIDI_TERMINATION_CLAIM_ABSENT;
  }
  return UINT64_MAX;
}
static inline uint64_t ipc_midi_direction_code(midi_port_direction_t value) {
  switch (value) {
    case MIDI_PORT_IN: return IPC_MIDI_DIRECTION_IN;
    case MIDI_PORT_OUT: return IPC_MIDI_DIRECTION_OUT;
  }
  return UINT64_MAX;
}
static inline uint64_t ipc_midi_binding_code(midi_port_state_t value) {
  switch (value) {
    case MIDI_PORT_UNBOUND: return IPC_MIDI_BINDING_UNBOUND;
    case MIDI_PORT_BOUND: return IPC_MIDI_BINDING_BOUND;
    case MIDI_PORT_AMBIGUOUS: return IPC_MIDI_BINDING_AMBIGUOUS;
  }
  return UINT64_MAX;
}
static inline uint64_t ipc_midi_event_code(midi_stream_event_type_t value) {
  switch (value) {
    case MIDI_STREAM_SHORT: return IPC_MIDI_EVENT_SHORT;
    case MIDI_STREAM_SYSEX_BEGIN: return IPC_MIDI_EVENT_SYSEX_BEGIN;
    case MIDI_STREAM_SYSEX_DATA: return IPC_MIDI_EVENT_SYSEX_DATA;
    case MIDI_STREAM_SYSEX_END: return IPC_MIDI_EVENT_SYSEX_END;
    case MIDI_STREAM_SYSEX_ABORT: return IPC_MIDI_EVENT_SYSEX_ABORT;
  }
  return UINT64_MAX;
}
static inline uint32_t midi_resource_status_code(midi_status_t status) {
  return ipc_midi_resource_code(midi_resource_from_status(status));
}
