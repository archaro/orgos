#include "commands.h"
#include <orgos/syscall.h>
#include <orgos/time.h>
#include <orgos/usb.h>

typedef console_command_result_t (*command_handler_t)(const char *args,
    console_command_output_t output);

static console_command_result_t help(const char *, console_command_output_t);
static console_command_result_t echo(const char *, console_command_output_t);
static console_command_result_t context(const char *, console_command_output_t);
static console_command_result_t uptime(const char *, console_command_output_t);
static console_command_result_t usb(const char *, console_command_output_t);
static console_command_result_t exit_command(const char *,
    console_command_output_t);

// One authoritative registration table for both lookup and help output.
static const struct {
  const char *name;
  command_handler_t handler;
  const char *description;
} commands[] = {
  {"help", help, "List local commands"},
  {"echo", echo, "Print literal argument text"},
  {"context", context, "Show execution context ID"},
  {"uptime", uptime, "Show time since OrgOS started"},
  {"usb", usb, "USB automatic enumeration: auto [status|on|off]"},
  {"exit", exit_command, "Return to the EL1 diagnostic console"}
};

static bool is_space(char byte) {
  return byte == ' ' || byte == '\t' || byte == '\r' || byte == '\n' ||
      byte == '\v' || byte == '\f';
}

static const char *skip_space(const char *text) {
  while (is_space(*text))
    text++;
  return text;
}

static bool equal(const char *left, const char *right) {
  while (*left && *left == *right) {
    left++;
    right++;
  }
  return *left == *right;
}

// Match one complete word; commit only on success. No retained tokens.
static bool word(const char **input, const char *expected) {
  const char *next = skip_space(*input);
  while (*expected && *next == *expected) {
    next++;
    expected++;
  }
  if (*expected || (*next && !is_space(*next)))
    return false;
  *input = skip_space(next);
  return true;
}

static bool text(console_command_output_t output, const char *string) {
  size_t length = 0;
  while (string[length])
    length++;
  return output(string, length);
}

static console_command_result_t message(console_command_output_t output,
    const char *string) {
  return text(output, string) ? COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
}

static console_command_result_t help(const char *args,
    console_command_output_t output) {
  if (*skip_space(args))
    return message(output, "Usage: help\r\n");
  for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++) {
    if (!text(output, commands[i].name) || !text(output, " - ") ||
        !text(output, commands[i].description) || !text(output, "\r\n"))
      return COMMAND_OUTPUT_ERROR;
  }
  return COMMAND_CONTINUE;
}

static console_command_result_t echo(const char *args,
    console_command_output_t output) {
  // Quotes, backslashes, internal spaces and trailing spaces are literal.
  if (!text(output, args) || !text(output, "\r\n"))
    return COMMAND_OUTPUT_ERROR;
  return COMMAND_CONTINUE;
}

static bool decimal(console_command_output_t output, uint64_t value) {
  char digits[20]; // Full UINT64_MAX needs twenty decimal digits.
  size_t start = sizeof(digits);
  do {
    digits[--start] = (char)('0' + value % 10);
    value /= 10;
  } while (value);
  return output(digits + start, sizeof(digits) - start);
}

static console_command_result_t context(const char *args,
    console_command_output_t output) {
  if (*skip_space(args))
    return message(output, "Usage: context\r\n");
  orgos_context_result_t result = orgos_get_context_id();
  if (result.status != SYSCALL_OK)
    return message(output, "Context identification failed.\r\n");
  if (!text(output, "Execution context: ") ||
      !decimal(output, result.context_id) || !text(output, "\r\n"))
    return COMMAND_OUTPUT_ERROR;
  return COMMAND_CONTINUE;
}

static console_command_result_t uptime(const char *args,
    console_command_output_t output) {
  if (*skip_space(args))
    return message(output, "Usage: uptime\r\n");
  orgos_uptime_result_t result = orgos_get_uptime();
  if (result.status == SYSCALL_EACCES)
    return message(output, "Uptime: permission denied.\r\n");
  if (result.status == SYSCALL_ENOENT || result.status == SYSCALL_ENOSYS)
    return message(output, "Time service unavailable.\r\n");
  if (result.status != SYSCALL_OK)
    return message(output, "Uptime query failed.\r\n");
  uint64_t seconds = result.microseconds / 1000000U;
  uint64_t days = seconds / 86400U;
  seconds %= 86400U;
  uint64_t hours = seconds / 3600U;
  seconds %= 3600U;
  uint64_t minutes = seconds / 60U;
  seconds %= 60U;
  if (!text(output, "OrgOS uptime: "))
    return COMMAND_OUTPUT_ERROR;
  if (days && (!decimal(output, days) ||
      !text(output, days == 1 ? " day, " : " days, ")))
    return COMMAND_OUTPUT_ERROR;
  if (!decimal(output, hours) || !text(output, "h ") ||
      !decimal(output, minutes) || !text(output, "m ") ||
      !decimal(output, seconds) || !text(output, "s\r\n"))
    return COMMAND_OUTPUT_ERROR;
  return COMMAND_CONTINUE;
}

static console_command_result_t usb(const char *args,
    console_command_output_t output) {
  if (!word(&args, "auto"))
    return message(output, "Usage: usb auto [status|on|off]\r\n");
  bool change = false, enabled = false;
  if (*args) {
    if (word(&args, "on")) {
      change = true;
      enabled = true;
    } else if (word(&args, "off")) {
      change = true;
    } else if (!word(&args, "status")) {
      return message(output, "Usage: usb auto [status|on|off]\r\n");
    }
    if (*args)
      return message(output, "Usage: usb auto [status|on|off]\r\n");
  }
  if (change) {
    orgos_status_t status = orgos_usb_set_auto_enabled(enabled);
    if (status == SYSCALL_EACCES)
      return message(output, "USB policy permission denied.\r\n");
    if (status == SYSCALL_ENOENT || status == SYSCALL_ENOSYS)
      return message(output, "USB policy service/operation unavailable.\r\n");
    if (status != SYSCALL_OK)
      return message(output, "USB policy change failed.\r\n");
    return message(output, enabled ? "USB auto enumeration: ON\r\n" :
        "USB auto enumeration: OFF\r\n");
  }
  orgos_usb_auto_result_t result = orgos_usb_get_auto_status();
  if (result.status == SYSCALL_EACCES)
    return message(output, "USB status: permission denied.\r\n");
  if (result.status == SYSCALL_ENOENT || result.status == SYSCALL_ENOSYS)
    return message(output, "USB status service unavailable.\r\n");
  if (result.status != SYSCALL_OK)
    return message(output, "USB status query failed.\r\n");
  const orgos_usb_auto_info_t *info = &result.info;
  if (!text(output, "USB automatic enumeration:\r\n  Enabled    : ") ||
      !text(output, info->enabled ? "Yes" : "No") ||
      !text(output, "\r\n  Pending    : ") ||
      !text(output, info->pending ? "Yes" : "No") ||
      !text(output, "\r\n  Attempts   : ") ||
      !decimal(output, info->attempts) ||
      !text(output, "\r\n  Successful : ") ||
      !decimal(output, info->successes) ||
      !text(output, "\r\n  Failed     : ") ||
      !decimal(output, info->failures) ||
      !text(output, "\r\n  Last result: "))
    return COMMAND_OUTPUT_ERROR;
  if (info->last_result_valid ? !decimal(output, info->last_result) :
      !text(output, "none"))
    return COMMAND_OUTPUT_ERROR;
  return message(output, "\r\n");
}

static console_command_result_t exit_command(const char *args,
    console_command_output_t output) {
  if (*skip_space(args))
    return message(output, "Usage: exit\r\n");
  return COMMAND_EXIT;
}

console_command_result_t console_command_dispatch(char *line,
    console_command_output_t output) {
  while (is_space(*line))
    line++;
  if (!*line)
    return COMMAND_CONTINUE;
  char *args = line;
  while (*args && !is_space(*args))
    args++;
  if (*args)
    *args++ = '\0';
  const char *remainder = skip_space(args);
  for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++)
    if (equal(line, commands[i].name))
      return commands[i].handler(remainder, output);
  return message(output, "No such command.\r\n");
}
