#pragma once

#include "midi.h"

// Private console helpers; the public MIDI API remains in midi.h.
void cmd_midi_port(const char *args);
void midi_console_emit(const midi_stream_event_t *event);
