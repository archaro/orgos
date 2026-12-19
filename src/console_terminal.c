#include "console.h"
#include "console_args.h"
#include "console_commands.h"
#include "console_session.h"
#include "el0_layout.h"
#include "terminal.h"

static const char *state_name(terminal_state_t state) {
  switch (state) {
    case TERMINAL_KERNEL: return "KERNEL";
    case TERMINAL_GRANT_PENDING: return "GRANT_PENDING";
    case TERMINAL_APPLICATION: return "APPLICATION";
    case TERMINAL_RECLAIM_PENDING: return "RECLAIM_PENDING";
  }
  return "INVALID";
}

void cmd_terminal(const char *args) {
  if (console_arg_word(&args, "console")) {
    unsigned int id = 0;
    bool valid = true;
    bool usb_policy = false, memory_observation = false;
    console_arg_uint(&args, &id); // Optional ID only before grant options.
    while (!console_arg_end(args)) {
      if (!usb_policy && console_arg_word(&args, "usb-policy"))
        usb_policy = true;
      else if (!memory_observation && console_arg_word(&args, "memory-observe"))
        memory_observation = true;
      else {
        valid = false;
        break;
      }
    }
    if (!valid || id >= EL0_CONTEXT_COUNT || !console_arg_end(args)) {
      console_puts("Usage: terminal console [0|1] [usb-policy] [memory-observe]\n");
      return;
    }
    switch (console_session_launch(id, usb_policy, memory_observation)) {
      case CONSOLE_SESSION_STARTED:
        break;
      case CONSOLE_SESSION_UNAVAILABLE:
        console_puts("Console launch unavailable: build with APP=console.\n");
        break;
      case CONSOLE_SESSION_INELIGIBLE:
        console_puts("Cannot launch console: requires KERNEL, quiescence and EMPTY slot.\n");
        break;
      case CONSOLE_SESSION_ADMISSION_FAILED:
        console_puts("Cannot admit console application.\n");
        break;
      case CONSOLE_SESSION_GRANT_FAILED:
        console_puts("Cannot request console terminal grant.\n");
        break;
      case CONSOLE_SESSION_POLICY_GRANT_FAILED:
        console_puts("Cannot grant console USB policy authority.\n");
        break;
      case CONSOLE_SESSION_OBSERVATION_GRANT_FAILED:
        console_puts("Cannot grant console memory observation authority.\n");
        break;
    }
    return;
  }
  if (!console_arg_end(args) && !console_arg_command(&args, "status")) {
    console_puts("Usage: terminal [status | console [0|1] [usb-policy] [memory-observe]]\n");
    return;
  }
  terminal_info_t info = terminal_get_info();
  console_printf("Terminal: %s\n", state_name(info.state));
  if (info.instance)
    console_printf("  Context %u, instance %llu\n", info.context_id,
        (unsigned long long)info.instance);
  console_printf("  Recovery guard: %s; guard bytes: %u\n",
      console_recovery_active() ? "Yes" : "No", console_recovery_discards());
}
