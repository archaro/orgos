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
static unsigned int calls, work_calls, commands;
static bool read_failure;
static char output_bytes[8192], lines[8][256];static size_t output_size;
void console_midi_work(void) { work_calls++; }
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
  calls=work_calls=commands=0;output_size=0;
  memset(lines,0,sizeof(lines));memset(output_bytes,0,sizeof(output_bytes));
  return console_application_main();
}
int main(void) {
  const unsigned char replacement[]="echo new\r\nrestart\r\nBAD\r\n";
  for (size_t split=1;split<=32;split++) {
    assert(run(replacement,sizeof(replacement)-1,split)==CONSOLE_EXIT_RESTART);
    assert(commands==2 && !strcmp(lines[0],"echo new") && !strcmp(lines[1],"restart"));
    assert(!strstr(output_bytes,"BAD") && work_calls>=calls);
    assert(strstr(output_bytes,"OrgOS> echo new") && !strstr(output_bytes,"Press Enter"));
  }
  const unsigned char ctrl_d[]="partial\004BAD\r\n";
  assert(run(ctrl_d,sizeof(ctrl_d)-1,32)==0 && !commands);
  const unsigned char exit[]="exit\nBAD\n";
  assert(run(exit,sizeof(exit)-1,32)==0 && commands==1 && !strcmp(lines[0],"exit"));
  read_failure=true;assert(run(exit,sizeof(exit)-1,32)==2);
  puts("Console input epochs: immediate prompt, first-command delivery, split CRLF, restart/exit/Ctrl-D suffix abandonment PASS");
}
