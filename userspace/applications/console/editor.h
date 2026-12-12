#pragma once

#include <stdbool.h>
#include <stddef.h>

// Application-private, zero-initialised editor. No I/O or terminal authority.
typedef struct {
  char line[256];
  size_t length;
  bool previous_cr;
  bool overflow; // Rejected input: discard on Enter unless Backspace/DEL corrects it.
} console_editor_t;

typedef enum {
  EDITOR_NONE, EDITOR_ECHO, EDITOR_ERASE, EDITOR_BELL,
  EDITOR_LINE, EDITOR_DISCARD, EDITOR_EXIT
} console_editor_action_t;

typedef struct {
  console_editor_action_t action;
  char echo; // Meaningful only for EDITOR_ECHO; includes converted tabs.
} console_editor_result_t;

// Feed one byte in order. EDITOR_LINE exposes a valid NUL-terminated line
// in editor->line, including empty/whitespace-only lines. The caller must
// finish synchronous consumption (including any in-place tokenisation)
// BEFORE the next feed, which may reuse the buffer. No queue or retained
// consumer pointer. Overflow rejects further ordinary input until a delimiter
// discards the line or Backspace/DEL deletes one visible byte and clears it.
// Rejected bytes are never buffered or restored. An uncorrected overflow
// produces EDITOR_DISCARD and never delivers the truncated line.
// On EDITOR_EXIT the caller must stop feeding and abandon the input suffix.
console_editor_result_t console_editor_feed(console_editor_t *editor,
    unsigned char byte);
