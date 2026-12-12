#pragma once

#include <stdbool.h>
#include <stddef.h>

// Application-private, zero-initialised editor. No I/O or terminal authority.
typedef struct {
  char line[256];
  size_t length;
  bool previous_cr;
  bool overflow;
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
// consumer pointer. EDITOR_DISCARD never delivers the truncated line.
// On EDITOR_EXIT the caller must stop feeding and abandon the input suffix.
console_editor_result_t console_editor_feed(console_editor_t *editor,
    unsigned char byte);
