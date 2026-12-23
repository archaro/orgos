#include "commands.h"
#include "args.h"
#include "presentation.h"
#include "memory_commands.h"
#include "system_commands.h"
#include "usb_midi_commands.h"
#include <orgos/format.h>
#include <orgos/syscall.h>
#include <orgos/time.h>
#include <orgos/usb.h>

typedef console_command_result_t (*command_handler_t)(const char *args,
    console_command_output_t output);

static console_command_result_t help(const char *, console_command_output_t);
static console_command_result_t echo(const char *, console_command_output_t);
static console_command_result_t context(const char *, console_command_output_t);
static console_command_result_t uptime(const char *, console_command_output_t);
console_command_result_t console_usb_auto(const char *, console_command_output_t);
static console_command_result_t restart_command(const char *,
    console_command_output_t);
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
  {"usb", console_usb_observe, "USB observations/requests; request status|timing|ack"},
  {"midi", console_midi_observe, "MIDI ports, I/O, verify/generate, cleanup and policy"},
  {"memory", console_memory, "Cached startup and aggregate memory information"},
  {"fdt", console_system_fdt, "Cached FDT metadata, memory or dma"},
  {"physmem", console_physmem, "Processed physical inventory"},
  {"page", console_page, "Live allocator geometry and statistics"},
  {"cache", console_system_cache, "Public cache geometry and restricted registers"},
  {"irq", console_system_irq, "IRQ counters/evidence; arm|clear|status"},
  {"el0ctx", console_system_el0ctx, "Context observation: status [0|1]"},
  {"terminal", console_system_terminal, "Terminal ownership and handover status"},
  {"kmap", console_system_kmap, "Mapping layout; audit [status|start|stop]"},
  {"pci", console_system_pci, "PCIe/MSI observations; msi mode [on|off]"},
  {"supervisor", console_system_supervisor, "Console recovery status or previous outcome"},
  {"restart", restart_command, "Request a fresh console instance"},
  {"exit", exit_command, "Complete this console instance"}
};

static bool equal(const char *left, const char *right) {
  while (*left && *left == *right) {
    left++;
    right++;
  }
  return *left == *right;
}

static console_command_result_t help(const char *args,
    console_command_output_t output) {
  if (!console_arg_end(args))
    return message(output, "Usage: help\r\n");
  for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++) {
    if (!formatted(output, "%s - %s\r\n", commands[i].name,
            commands[i].description))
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

static console_command_result_t context(const char *args,
    console_command_output_t output) {
  if (!console_arg_end(args))
    return message(output, "Usage: context\r\n");
  orgos_context_result_t result = orgos_get_context_id();
  if (result.status != SYSCALL_OK)
    return message(output, "Context identification failed.\r\n");
  if (!formatted(output, "Execution context: %llu\r\n",
          (unsigned long long)result.context_id))
    return COMMAND_OUTPUT_ERROR;
  return COMMAND_CONTINUE;
}

static console_command_result_t uptime(const char *args,
    console_command_output_t output) {
  if (!console_arg_end(args))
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
  if (days && !formatted(output, "%llu%s", (unsigned long long)days,
          days == 1 ? " day, " : " days, "))
    return COMMAND_OUTPUT_ERROR;
  if (!formatted(output, "%lluh %llum %llus\r\n",
          (unsigned long long)hours, (unsigned long long)minutes,
          (unsigned long long)seconds))
    return COMMAND_OUTPUT_ERROR;
  return COMMAND_CONTINUE;
}

console_command_result_t console_usb_auto(const char *args,
    console_command_output_t output) {
  if (!console_arg_word(&args, "auto"))
    return message(output, "Usage: usb auto [status|on|off]\r\n");
  bool change = false, enabled = false;
  if (!console_arg_end(args)) {
    if (console_arg_command(&args, "on")) {
      change = true;
      enabled = true;
    } else if (console_arg_command(&args, "off")) {
      change = true;
    } else if (!console_arg_command(&args, "status")) {
      return message(output, "Usage: usb auto [status|on|off]\r\n");
    }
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
  if (!formatted(output, "USB automatic enumeration:\r\n  Enabled    : %s"
          "\r\n  Pending    : %s\r\n  Attempts   : %u"
          "\r\n  Successful : %u\r\n  Failed     : %u"
          "\r\n  Last result: ", info->enabled ? "Yes" : "No",
          info->pending ? "Yes" : "No", (unsigned int)info->attempts,
          (unsigned int)info->successes, (unsigned int)info->failures))
    return COMMAND_OUTPUT_ERROR;
  if (info->last_result_valid ?
      !formatted(output, "%u", (unsigned int)info->last_result) :
      !text(output, "none"))
    return COMMAND_OUTPUT_ERROR;
  return message(output, "\r\n");
}

static console_command_result_t restart_command(const char *args,
    console_command_output_t output) {
  if (!console_arg_end(args))
    return message(output, "Usage: restart\r\n");
  return COMMAND_RESTART;
}

static console_command_result_t exit_command(const char *args,
    console_command_output_t output) {
  if (!console_arg_end(args))
    return message(output, "Usage: exit\r\n");
  return COMMAND_EXIT;
}

console_command_result_t console_command_dispatch(char *line,
    console_command_output_t output) {
  while (console_arg_space(*line))
    line++;
  if (!*line)
    return COMMAND_CONTINUE;
  char *args = line;
  while (*args && !console_arg_space(*args))
    args++;
  if (*args)
    *args++ = '\0';
  const char *remainder = console_arg_skip(args);
  for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++)
    if (equal(line, commands[i].name))
      return commands[i].handler(remainder, output);
  return message(output, "No such command.\r\n");
}
