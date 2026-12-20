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
// H2.10.12 must add exact-owner session cancellation before native close.
// No public event/session operations or cancellation are implemented here.
