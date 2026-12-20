#pragma once
#include "commands.h"
#include <stdint.h>
#include <stdbool.h>

// One explicit application work cycle. No output, dispatch or recursive work.
void console_midi_work(void);
console_command_result_t console_midi_work_command(const char *args,
    console_command_output_t out, bool *handled);
bool console_midi_work_conflict(uint64_t resource, bool input);
