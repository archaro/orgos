#pragma once
#include "commands.h"
#include <stdint.h>
#include <stdbool.h>

// One explicit application work cycle. No output, dispatch or recursive work.
void console_midi_work(void);
// Called only after input batching and presentation are complete.
int64_t console_midi_wait(void);
console_command_result_t console_midi_work_command(const char *args,
    console_command_output_t out);
bool console_midi_work_conflict(uint64_t resource, bool input);
