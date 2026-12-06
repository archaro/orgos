#pragma once

// Dispatch the MIDI command family.
// The outer console has already consumed "midi".
void console_midi_command(const char *args);

// Foreground-only: at most 32 receive events and one transmit attempt.
// Does not print, wait, delay or service USB recursively.
void console_midi_service(void);
