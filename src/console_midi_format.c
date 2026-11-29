#include "console.h"
#include "console_midi_internal.h"

// Both diagnostics print an already-parsed event, not a parser output batch.
void midi_console_emit(const midi_stream_event_t *event) {
  if (event->type == MIDI_STREAM_SHORT) {
    const midi_short_message_t *message = &event->message;
    console_puts("  ");
    console_puthex(message->status, 2U);
    for (unsigned int j = 1U; j < message->length; j++) {
      console_putc(' ');
      console_puthex(message->data[j - 1U], 2U);
    }
    console_putc('\n');
    return;
  }
  switch (event->type) {
    case MIDI_STREAM_SYSEX_BEGIN:
      console_puts("  SysEx BEGIN\n");
      break;
    case MIDI_STREAM_SYSEX_DATA:
      console_puts("  SysEx DATA ");
      console_puthex(event->byte, 2U);
      console_putc('\n');
      break;
    case MIDI_STREAM_SYSEX_END:
      console_puts("  SysEx END\n");
      break;
    case MIDI_STREAM_SYSEX_ABORT:
      console_puts("  SysEx ABORT");
      if (event->byte != 0U) {
        console_puts(" (status ");
        console_puthex(event->byte, 2U);
        console_putc(')');
      }
      console_putc('\n');
      break;
    default:
      break;
  }
}

