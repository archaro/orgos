#pragma once

#include "midi_ports.h"

// Exact native definition lifetime, foreground only. Retain before acquiring
// a public resource; release only after its native permission/claims close.
// Binding changes preserve retention. Retention blocks definition removal.
bool midi_port_definition_retain(unsigned int id, uint32_t serial);
bool midi_port_definition_release(unsigned int id, uint32_t serial);
bool midi_port_definition_retained(unsigned int id, uint32_t serial);

// Foreground coordination after the registry has inspected USB topology.
// This retires old application events and revokes obsolete open permissions.
void midi_port_io_service(void);
// Mirrors midi_port_read ordering, without dequeue or device-wide snapshots.
midi_status_t midi_port_readable(const midi_port_handle_t *handle);
