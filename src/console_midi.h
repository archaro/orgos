#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "midi.h"

// Read-only diagnostic progress; neither opens ports nor drains queues.
typedef struct {
  bool receiving, generating, generated_complete;
  uint64_t received, mismatches;
  unsigned int expected, generated, requested;
} console_midi_progress_t;
console_midi_progress_t console_midi_progress(void);

// Private foreground diagnostic job. A successful start returns a nonzero
// run identity. Stop affects only that run, retaining counters and queued
// output; it neither closes the port nor prints into an active exchange.
midi_status_t console_midi_generate_start(unsigned int port,
    unsigned int count, unsigned int rate, uint64_t *run);
void console_midi_generate_stop(uint64_t run);

// Dispatch the MIDI command family.
// The outer console has already consumed "midi".
void console_midi_command(const char *args);

// Foreground-only: at most 32 receive events and one transmit attempt.
// Does not print, wait, delay or service USB recursively.
void console_midi_service(void);
