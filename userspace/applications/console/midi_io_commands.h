#pragma once
#include "commands.h"
// I/O grammar after the MIDI port prefix, or COMMAND_UNHANDLED.
console_command_result_t console_midi_io(const char *args,
    console_command_output_t output);
console_command_result_t console_midi_cleanup(const char *args,
    console_command_output_t output);
