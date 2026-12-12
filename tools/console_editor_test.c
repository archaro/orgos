// Focused host check of the actual application editor, without kernel mocks.
// Build/run instructions and physical acceptance are in docs/testing.md.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../userspace/applications/console/editor.h"

static void expect(console_editor_t *editor, unsigned char byte,
    console_editor_action_t action) {
  console_editor_result_t result = console_editor_feed(editor, byte);
  assert(result.action == action);
  if (action == EDITOR_ECHO)
    assert(result.echo == (byte == '\t' ? ' ' : (char)byte));
}

static void line(console_editor_t *editor, unsigned char delimiter,
    const char *expected) {
  expect(editor, delimiter, EDITOR_LINE);
  assert(strcmp(editor->line, expected) == 0);
  assert(editor->length == 0 && !editor->overflow);
}

static void editing(void) {
  console_editor_t editor = {0};
  expect(&editor, '\b', EDITOR_NONE);
  expect(&editor, 0x7f, EDITOR_NONE);
  expect(&editor, 'a', EDITOR_ECHO);
  expect(&editor, 'b', EDITOR_ECHO);
  expect(&editor, '\b', EDITOR_ERASE);
  expect(&editor, '\t', EDITOR_ECHO);
  expect(&editor, 'c', EDITOR_ECHO);
  expect(&editor, 0x7f, EDITOR_ERASE);
  expect(&editor, 'd', EDITOR_ECHO);
  line(&editor, '\r', "a d");
  // Completion storage remains valid until synchronous consumption ends.
  editor.line[0] = 'A'; // A future consumer may tokenise/mutate in place.
  expect(&editor, '\n', EDITOR_NONE); // CRLF split over separate reads.
  line(&editor, '\n', "");
  expect(&editor, '\t', EDITOR_ECHO);
  expect(&editor, ' ', EDITOR_ECHO);
  line(&editor, '\n', "  ");
  line(&editor, '\r', "");
  expect(&editor, 0x1b, EDITOR_NONE); // Breaks immediate CRLF adjacency.
  line(&editor, '\n', "");

  // Every unsupported control/high byte is ignored, not a sequence parser.
  for (unsigned int byte = 0; byte <= 255; byte++) {
    if (byte >= 0x20 && byte <= 0x7e) {
      expect(&editor, (unsigned char)byte, EDITOR_ECHO);
    } else if (byte != 4 && byte != 8 && byte != 9 && byte != 10 &&
        byte != 13 && byte != 127) {
      size_t length = editor.length;
      expect(&editor, (unsigned char)byte, EDITOR_NONE);
      assert(editor.length == length);
    }
  }
  expect(&editor, 0x1b, EDITOR_NONE);
  expect(&editor, '[', EDITOR_ECHO);
  expect(&editor, 'A', EDITOR_ECHO); // Printable escape suffix is ordinary text.
  expect(&editor, '\n', EDITOR_LINE);
  assert(strlen(editor.line) == 97);
  for (unsigned int i = 0; i < 95; i++)
    assert(editor.line[i] == (char)(0x20 + i));
  assert(strcmp(editor.line + 95, "[A") == 0);
}

static void batches(void) {
  console_editor_t editor = {0};
  static const unsigned char batch[] = "one\r\ntwo\n\n \t\r";
  static const char *const expected[] = {"one", "two", "", "  "};
  size_t completed = 0;
  for (size_t i = 0; i < sizeof(batch) - 1; i++) {
    console_editor_result_t result = console_editor_feed(&editor, batch[i]);
    if (result.action == EDITOR_LINE) {
      assert(completed < sizeof(expected) / sizeof(expected[0]));
      assert(strcmp(editor.line, expected[completed++]) == 0);
    } else {
      assert(result.action == EDITOR_ECHO || result.action == EDITOR_NONE);
    }
  }
  assert(completed == 4);
  expect(&editor, '\n', EDITOR_NONE); // Next batch starts with CR's LF.
  line(&editor, '\n', "");
}

static void boundaries(void) {
  struct {
    unsigned char before[16];
    console_editor_t editor;
    unsigned char after[16];
  } guarded = {.before = {0xa5}, .after = {0x5a}};
  console_editor_t *editor = &guarded.editor;
  char expected[256];
  memset(expected, 'x', 255);
  expected[255] = '\0';
  for (size_t i = 0; i < 255; i++)
    expect(editor, 'x', EDITOR_ECHO);
  assert(editor->length == 255 && !editor->overflow);
  line(editor, '\n', expected); // Exactly 255 is valid and terminated.
  for (size_t i = 0; i < 255; i++)
    expect(editor, 'x', EDITOR_ECHO);
  expect(editor, 0x7f, EDITOR_ERASE);
  expect(editor, '\t', EDITOR_ECHO); // Refill without overflow.
  expected[254] = ' ';
  line(editor, '\n', expected);

  for (size_t i = 0; i < 255; i++)
    expect(editor, 'x', EDITOR_ECHO);
  editor->line[255] = 'Z';
  expect(editor, '\t', EDITOR_BELL); // 256th acceptable byte, one bell.
  expect(editor, 'y', EDITOR_NONE);
  assert(editor->overflow && editor->length == 255);
  assert(editor->line[255] == 'Z');
  expect(editor, 4, EDITOR_EXIT); // Available even after overflow.
  assert(editor->overflow && editor->length == 255);
  // Independently exercise rejection/recovery; an exiting caller stops feeding.
  expect(editor, '\r', EDITOR_DISCARD);
  assert(editor->line[255] == '\0');
  assert(!editor->overflow && editor->length == 0);
  expect(editor, '\n', EDITOR_NONE);
  expect(editor, 'o', EDITOR_ECHO);
  expect(editor, 'k', EDITOR_ECHO);
  line(editor, '\n', "ok");
  expect(editor, 'x', EDITOR_ECHO);
  expect(editor, 4, EDITOR_EXIT);
  assert(editor->length == 1); // Incomplete input is never delivered.
  assert(guarded.before[0] == 0xa5 && guarded.after[0] == 0x5a);
  for (size_t i = 1; i < 16; i++)
    assert(guarded.before[i] == 0 && guarded.after[i] == 0);
}

static void overflow_correction(void) {
  const unsigned char deletions[] = {'\b', 0x7f};
  for (size_t control = 0; control < sizeof(deletions); control++) {
    console_editor_t editor = {0};
    char expected[256];
    memset(expected, 'x', 254);
    expected[254] = '\0';
    for (size_t i = 0; i < 255; i++)
      expect(&editor, 'x', EDITOR_ECHO);
    expect(&editor, 'y', EDITOR_BELL);
    expect(&editor, 'z', EDITOR_NONE);
    expect(&editor, '\t', EDITOR_NONE);
    // One deletion erases a visible x despite several rejected bytes.
    expect(&editor, deletions[control], EDITOR_ERASE);
    assert(editor.length == 254 && !editor.overflow);
    line(&editor, '\r', expected); // Correction can complete without refilling.
    expect(&editor, '\n', EDITOR_NONE);
    expect(&editor, deletions[control], EDITOR_NONE); // Protect empty prompt.

    for (size_t i = 0; i < 255; i++)
      expect(&editor, 'x', EDITOR_ECHO);
    expect(&editor, '\t', EDITOR_BELL);
    expect(&editor, deletions[control], EDITOR_ERASE);
    expect(&editor, 'z', EDITOR_ECHO); // Refill to exactly 255.
    expect(&editor, 'y', EDITOR_BELL); // A new overflow episode rings again.
    expect(&editor, deletions[control], EDITOR_ERASE);
    expect(&editor, 'w', EDITOR_ECHO);
    expected[254] = 'w';
    expected[255] = '\0';
    line(&editor, '\n', expected); // No rejected byte reaches the consumer.
  }
}

int main(void) {
  editing();
  batches();
  boundaries();
  overflow_correction();
  puts("Console editor: PASS");
  return 0;
}
