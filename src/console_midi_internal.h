#pragma once

#include "midi.h"
#include "console_midi.h"

// Private console helpers; the public MIDI API remains in midi.h.
void cmd_midi_port(const char *args);
void midi_console_emit(const midi_stream_event_t *event);
void console_midi_generate_command(const char *args,
    const midi_port_handle_t handles[MIDI_PORT_CAPACITY]);
void console_midi_generate_service(void);
void console_midi_generate_progress(console_midi_progress_t *progress);
