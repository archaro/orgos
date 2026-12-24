#pragma once

#include <stdbool.h>
#include <stddef.h>

typedef enum {
  COMMAND_CONTINUE,
  COMMAND_EXIT,
  COMMAND_RESTART,
  COMMAND_OUTPUT_ERROR,
  COMMAND_UNHANDLED // Internal subcommand routing; never an output failure.
} console_command_result_t;

// Application-private presentation callback: copy/consume bytes before return.
// False is terminal output failure; the dispatcher stops without retrying.
// The session owner supplies staging, partial WRITE handling and final flush.
typedef bool (*console_command_output_t)(const char *bytes, size_t length);

// Borrow one valid NUL-terminated editor line, at most 255 characters.
// Split the command in place; argument remainder is otherwise unchanged.
// Dispatch and all output callbacks finish synchronously. No pointer into
// the line or callback buffers is retained. No editor/lifecycle mutation.
console_command_result_t console_command_dispatch(char *line,
    console_command_output_t output);
