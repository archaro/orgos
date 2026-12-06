#pragma once

#include <stdbool.h>
#include <stdint.h>

// Read-only diagnostic progress; neither opens ports nor drains queues.
typedef struct {
  bool receiving, generating, generated_complete;
  uint64_t received, mismatches;
  unsigned int expected, generated, requested;
} console_midi_progress_t;
console_midi_progress_t console_midi_progress(void);

// Dispatch the MIDI command family.
// The outer console has already consumed "midi".
void console_midi_command(const char *args);

// Foreground-only: at most 32 receive events and one transmit attempt.
// Does not print, wait, delay or service USB recursively.
void console_midi_service(void);
