#include <orgos/console.h>
#include <stdbool.h>
#include "editor.h"

static console_editor_t editor;
static unsigned char input[32];
static unsigned char presentation[128];
static size_t pending;

// Application-local: each retry traps, including successful zero progress.
// All callers supply messages within the public 256-byte IPC limit.
static bool output(const void *buffer, size_t length) {
  const unsigned char *bytes = buffer;
  while (length) {
    orgos_console_result_t r = orgos_console_write(bytes, length);
    if (r.status != SYSCALL_OK)
      return false; // Effects may have occurred; no safe retry position.
    bytes += r.count;
    length -= r.count;
  }
  return true;
}

static bool flush(void) {
  if (!output(presentation, pending))
    return false;
  pending = 0;
  return true;
}

// Coalesce presentation in byte order, flushing when full and at explicit
// consumer/read/exit boundaries. A failed WRITE ends the session; the
// staging buffer is never retried after an error.
static bool present(const char *bytes, size_t length) {
  for (size_t i = 0; i < length; i++) {
    if (pending == sizeof(presentation) && !flush())
      return false;
    presentation[pending++] = (unsigned char)bytes[i];
  }
  return true;
}

// Synchronous completed-line consumer. The buffer is borrowed until return
// and may be tokenised in place by a subsequent package. No interpretation
// or diagnostic echo is needed here; do not retain the pointer.
static void completed_line(char *line) {
  (void)line;
}

int main(void) {
  static const char banner[] =
      "OrgOS EL0 console\r\n"
      "Line editing: Backspace/DEL, Tab as space; 255 characters maximum.\r\n"
      "Ctrl-D returns to EL1. No command interpretation.\r\n"
      "OrgOS> ";
  if (!output(banner, sizeof(banner) - 1))
    return 1; // WRITE or reply protocol error.
  for (;;) {
    orgos_console_result_t r = orgos_console_read(input, sizeof(input));
    if (r.status != SYSCALL_OK)
      return 2; // READ or reply protocol error.
    // Process only returned bytes; a short/empty READ is ordinary progress.
    for (size_t i = 0; i < r.count; i++) {
      console_editor_result_t event = console_editor_feed(&editor, input[i]);
      switch (event.action) {
        case EDITOR_NONE:
          break;
        case EDITOR_ECHO:
          if (!present(&event.echo, 1))
            return 1;
          break;
        case EDITOR_ERASE:
          if (!present("\b \b", 3))
            return 1;
          break;
        case EDITOR_BELL:
          if (!present("\a", 1))
            return 1;
          break;
        case EDITOR_LINE:
        case EDITOR_DISCARD:
          if (!present("\r\n", 2) || !flush())
            return 1;
          if (event.action == EDITOR_LINE) {
            completed_line(editor.line); // Finish before feeding another byte.
          } else {
            static const char discarded[] =
                "Input line too long; command discarded.\r\n";
            if (!present(discarded, sizeof(discarded) - 1))
              return 1;
          }
          if (!present("OrgOS> ", 7))
            return 1;
          break;
        case EDITOR_EXIT:
          // Earlier bytes are presented; the rest of this READ is abandoned.
          return flush() ? 0 : 1;
      }
    }
    if (!flush()) // Never wait for more input with unflushed typed output.
      return 1;
  }
}
