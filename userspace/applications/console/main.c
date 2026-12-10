#include <orgos/console.h>
#include <stdbool.h>

// Application-local: each retry traps, including successful zero progress.
// All callers supply messages shorter than the public 256-byte IPC limit.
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

int main(void) {
  static const char banner[] =
      "OrgOS EL0 console\r\n"
      "Printable echo; Ctrl-D completes. Editing is not yet available.\r\n"
      "OrgOS> ";
  if (!output(banner, sizeof(banner) - 1))
    return 1; // WRITE or reply protocol error.
  bool last_cr = false;
  for (;;) {
    unsigned char byte;
    orgos_console_result_t r = orgos_console_read(&byte, 1);
    if (r.status != SYSCALL_OK)
      return 2; // READ or reply protocol error.
    if (!r.count)
      continue; // The next attempt makes another IPC syscall.
    if (byte == 0x04)
      return 0;
    if (byte == '\n' && last_cr) {
      last_cr = false;
      continue;
    }
    last_cr = byte == '\r';
    if (byte == '\r' || byte == '\n') {
      static const char newline[] = "\r\nOrgOS> ";
      if (!output(newline, sizeof(newline) - 1))
        return 1;
    } else if (byte >= 0x20 && byte <= 0x7e) {
      if (!output(&byte, 1))
        return 1;
    }
  }
}
