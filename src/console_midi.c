#include <stdbool.h>
#include <stdint.h>

#include "console.h"
#include "application.identity.h"
#include "console_args.h"
#include "console_midi.h"
#include "console_midi_internal.h"
#include "xhci_transfer.h"
#include "usb_midi_rx.h"
#include "midi_auto.h"
#include "midi_input.h"
#include "midi_output.h"
#include "midi_resources.h"
#include "el0_context.h"

#if !EMBEDDED_APPLICATION_IS_CONSOLE
static void cmd_midi_auto(const char *args) {
  if (console_arg_command(&args, "on")) {
    midi_auto_set_enabled(true);
    console_puts("Automatic MIDI reception: ON\n");
    return;
  }
  if (console_arg_command(&args, "off")) {
    midi_auto_set_enabled(false);
    console_puts("Automatic MIDI reception: OFF\n");
    console_puts("Existing MIDI services retain their ownership.\n");
    console_puts("Disconnect and reconnect to reserve "
        "a device for diagnostics.\n");
    return;
  }
  if (console_arg_end(args) || console_arg_command(&args, "status")) {

    midi_auto_info_t info = {0};
    if (!midi_auto_get_info(&info)) {
      console_puts("Automatic MIDI reception unavailable.\n");
      return;
    }
    console_puts("Automatic MIDI attachment:\n");
    console_printf("  Enabled     : %s\n", info.enabled ? "Yes" : "No");
    console_printf("  Attempts    : %u\n", (unsigned int)info.attempts);
    console_printf("  IN started  : %u\n", (unsigned int)info.started);
    console_printf("  IN skipped  : %u\n", (unsigned int)info.skipped);
    console_printf("  IN failed   : %u\n", (unsigned int)info.failed);
    console_printf("  OUT started : %u\n", (unsigned int)info.output_started);
    console_printf("  OUT skipped : %u\n", (unsigned int)info.output_skipped);
    console_printf("  OUT failed  : %u\n", (unsigned int)info.output_failed);
    console_printf("  IN retries  : %u\n", (unsigned int)info.input_retries);
    console_printf("  OUT retries : %u\n", (unsigned int)info.output_retries);
    console_printf("  IN terminal : %u\n", (unsigned int)info.input_terminal);
    console_printf("  OUT terminal: %u\n",
        (unsigned int)info.output_terminal);
    console_printf("  IN pending  : %u\n", (unsigned int)info.input_pending);
    console_printf("  OUT pending : %u\n", (unsigned int)info.output_pending);
    if (info.attempts != 0U)
      console_printf("  Last gen   : %u\n",
          (unsigned int)info.last_generation);
    return;
  }
  console_puts("Usage: midi auto [on | off | status]\n");
}

#endif

void console_midi_command(const char *args) {
  if (console_arg_word(&args,"cleanup")) {
    unsigned int context;el0_context_info_t owner;midi_cleanup_info_t info;
    if (!console_arg_uint(&args,&context) || !console_arg_end(args) ||
        !el0_context_get_info(context,&owner) ||
        !midi_resources_cleanup_info(context,owner.instance,&info)) {
      console_puts("EL1 usage: midi cleanup <current context>\n");return;
    }
    console_printf("MIDI cleanup: resources %llu sessions %llu blocked %llu, "
        "phase %llu result %llu, %llu us, attempts %llu\n",
        (unsigned long long)info.resources,(unsigned long long)info.sessions,
        (unsigned long long)info.blocked,(unsigned long long)info.phase,
        (unsigned long long)info.result,(unsigned long long)info.duration_us,
        (unsigned long long)info.attempts);
    return; // Fixed read-only development observation; no cleanup invocation.
  }
  if (console_arg_word(&args, "input")) {
    if (console_arg_command(&args, "selftest"))
      console_printf("MIDI input FIFO overflow: %s\n",
          midi_input_backpressure_selftest() ? "PASS" : "FAIL");
    else
      console_puts("EL1 usage: midi input selftest\n");
    return;
  }
  if (console_arg_word(&args, "auto")) {
#if !EMBEDDED_APPLICATION_IS_CONSOLE
    cmd_midi_auto(args);
#else
    console_puts("MIDI attachment policy: use EL0 midi auto.\n");
#endif
    return;
  }
#if !EMBEDDED_APPLICATION_IS_CONSOLE
  if (console_arg_word(&args, "port")) {
    cmd_midi_port(args);
    return;
  }
#endif
#if EMBEDDED_APPLICATION_IS_CONSOLE
  console_puts("Use EL0 for MIDI ports, I/O and verify/generate.\n"
      "EL1: midi input selftest | cleanup <context>\n");
#else
  console_puts("Usage: midi [auto | input selftest | port]\n");
#endif
}

