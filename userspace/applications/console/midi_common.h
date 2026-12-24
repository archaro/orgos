#pragma once
#include "commands.h"
#include <orgos/observation.h>
#include <stdint.h>

// Logical definition/cable bounds, independent of resource/session capacity.
#define CONSOLE_MIDI_PORT_LIMIT 32U
#define CONSOLE_MIDI_CABLE_LIMIT 16U

typedef struct { uint64_t id; bool exact; } console_midi_target_t;
bool console_midi_target(const char **args, console_midi_target_t *target,
    bool session);
console_command_result_t console_midi_resolve(console_command_output_t out,
    console_midi_target_t *target, bool session);
console_command_result_t console_midi_select_resource(console_command_output_t out,
    uint64_t *id, bool exact);
const char *console_midi_result_name(uint32_t code);
console_command_result_t console_midi_error(console_command_output_t out,
    orgos_observation_call_t call, uint32_t result);
