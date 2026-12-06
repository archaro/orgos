#include "console.h"
#include "console_args.h"
#include "console_commands.h"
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
  if (!console_arg_end(args) && !console_arg_command(&args, "status")) {
    console_puts("Usage: terminal [status]\n");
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
