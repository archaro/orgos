#pragma once
#include <stdint.h>
#include "commands.h"
console_command_result_t console_midi_io(const char *args,
    console_command_output_t output,bool *handled);

console_command_result_t console_midi_select_resource(console_command_output_t out,
    uint64_t *id, bool exact);
