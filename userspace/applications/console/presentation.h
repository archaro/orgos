#pragma once
#include "commands.h"
#include <orgos/format.h>

// Adapt the checked shared formatter to application-local presentation.
static inline bool formatted_putc(char c, void *context) {
  console_command_output_t output = *(console_command_output_t *)context;
  return output(&c, 1);
}

static inline bool formatted(console_command_output_t output, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));

static inline bool formatted(console_command_output_t output, const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  bool ok = format_vprintf_checked(formatted_putc, &output, fmt, args);
  va_end(args);
  return ok;
}

static inline bool text(console_command_output_t output, const char *string) {
  size_t length = 0;
  while (string[length])
    length++;
  return output(string, length);
}

static inline console_command_result_t message(console_command_output_t output,
    const char *string) {
  return text(output, string) ? COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
}

