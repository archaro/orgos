#include "editor.h"

console_editor_result_t console_editor_feed(console_editor_t *editor,
    unsigned char byte) {
  if (byte == 0x04)
    return (console_editor_result_t){EDITOR_EXIT, 0};
  if (byte == '\n' && editor->previous_cr) {
    editor->previous_cr = false;
    return (console_editor_result_t){EDITOR_NONE, 0};
  }
  editor->previous_cr = byte == '\r';
  if (byte == '\r' || byte == '\n') {
    console_editor_action_t action = editor->overflow ?
        EDITOR_DISCARD : EDITOR_LINE;
    editor->line[editor->length] = '\0';
    editor->length = 0;
    editor->overflow = false;
    return (console_editor_result_t){action, 0};
  }
  if (byte == '\b' || byte == 0x7f) {
    if (!editor->length)
      return (console_editor_result_t){EDITOR_NONE, 0};
    editor->length--;
    // Delete one visible character, not a rejected (unbuffered) byte.
    // Explicit correction makes the retained line eligible again.
    editor->overflow = false;
    return (console_editor_result_t){EDITOR_ERASE, 0};
  }
  if (editor->overflow)
    return (console_editor_result_t){EDITOR_NONE, 0};
  if (byte == '\t')
    byte = ' ';
  if (byte < 0x20 || byte > 0x7e)
    return (console_editor_result_t){EDITOR_NONE, 0};
  if (editor->length == sizeof(editor->line) - 1) {
    editor->overflow = true;
    return (console_editor_result_t){EDITOR_BELL, 0};
  }
  editor->line[editor->length++] = (char)byte;
  return (console_editor_result_t){EDITOR_ECHO, (char)byte};
}
