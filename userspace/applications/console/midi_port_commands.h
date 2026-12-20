#pragma once
#include "commands.h"
#include <orgos/observation.h>
console_command_result_t console_midi_ports(const char *args,
    console_command_output_t output, bool *handled);

const char *console_midi_result_name(uint32_t code);
console_command_result_t console_midi_error(console_command_output_t output,
    orgos_observation_call_t call,uint32_t result);
