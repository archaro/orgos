// Actual application main/editor; public transport and command sink modeled.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <orgos/console.h>
#define main console_application_main
#include "../userspace/applications/console/main.c"
#undef main
static const unsigned char *stream;
static size_t stream_size, consumed, batch;
static unsigned int calls, work_calls, commands, wait_calls;
static bool read_failure;
static char output_bytes[8192], lines[8][256];static size_t output_size;
void console_midi_work(void) { work_calls++; }
int64_t console_midi_wait(void) { assert(!pending); wait_calls++; return SYSCALL_OK; }
orgos_console_result_t orgos_console_write(const void *data,size_t length) {
  assert(length<=128 && output_size+length<sizeof(output_bytes));
  memcpy(output_bytes+output_size,data,length);output_size+=length;
  return (orgos_console_result_t){.count=length};
}
orgos_console_result_t orgos_console_read(void *data,size_t capacity) {
  assert(capacity==32 && ++calls<100);
  if (read_failure) return (orgos_console_result_t){.status=SYSCALL_EFAULT};
  // Include an ordinary zero-progress READ between partial input batches.
  if (calls==2) return (orgos_console_result_t){0};
  assert(consumed<stream_size);
  size_t n=stream_size-consumed;
  if (n>capacity)n=capacity;if(n>batch)n=batch;
  memcpy(data,stream+consumed,n);consumed+=n;
  return (orgos_console_result_t){.count=n};
}
console_command_result_t console_command_dispatch(char *line,
    console_command_output_t out) {
  (void)out;assert(commands<8);strcpy(lines[commands++],line);
  return !strcmp(line,"restart") ? COMMAND_RESTART :
      !strcmp(line,"exit") ? COMMAND_EXIT : COMMAND_CONTINUE;
}
static int run(const unsigned char *bytes,size_t n,size_t split) {
  editor=(console_editor_t){0};pending=0;
  stream=bytes;stream_size=n;consumed=0;batch=split;
  calls=work_calls=commands=wait_calls=0;output_size=0;
  memset(lines,0,sizeof(lines));memset(output_bytes,0,sizeof(output_bytes));
  return console_application_main();
}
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

static void editor_tests(void) {
  editing();
  batches();
  boundaries();
  overflow_correction();
  puts("Console editor: PASS");
}

int main(void) {
  editor_tests();
  const unsigned char replacement[]="echo new\r\nrestart\r\nBAD\r\n";
  for (size_t split=1;split<=32;split++) {
    assert(run(replacement,sizeof(replacement)-1,split)==CONSOLE_EXIT_RESTART);
    assert(commands==2 && !strcmp(lines[0],"echo new") && !strcmp(lines[1],"restart"));
    assert(!strstr(output_bytes,"BAD") && work_calls>=calls);
    assert(wait_calls==calls-1); // Includes empty batches; excludes completed EXIT.
    assert(strstr(output_bytes,"OrgOS> echo new") && !strstr(output_bytes,"Press Enter"));
  }
  const unsigned char ctrl_d[]="partial\004BAD\r\n";
  assert(run(ctrl_d,sizeof(ctrl_d)-1,32)==0 && !commands);
  const unsigned char exit[]="exit\nBAD\n";
  assert(run(exit,sizeof(exit)-1,32)==0 && commands==1 && !strcmp(lines[0],"exit"));
  read_failure=true;assert(run(exit,sizeof(exit)-1,32)==2);
  puts("Console input epochs: immediate prompt, first-command delivery, split CRLF, restart/exit/Ctrl-D suffix abandonment PASS");
}
