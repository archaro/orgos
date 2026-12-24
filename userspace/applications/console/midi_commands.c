#include "midi_commands.h"
#include "midi_work.h"
#include "midi_io_commands.h"
#include "midi_port_commands.h"
#include "usb_midi_commands.h"
#include "args.h"

// Parse the domain prefix once. Each port handler claims only its grammar.
// Separate call branches keep observation/management frames off MIDI work.
console_command_result_t console_midi_observe(const char *args,
    console_command_output_t out) {
  const char *original=args;
  if (console_arg_word(&args,"port")) {
    console_command_result_t result=console_midi_work_command(args,out);
    if (result!=COMMAND_UNHANDLED) return result;
    result=console_midi_io(args,out);
    return result!=COMMAND_UNHANDLED ? result : console_midi_ports(args,out);
  }
  if (console_arg_word(&args,"cleanup")) return console_midi_cleanup(args,out);
  return console_midi_observations(original,out);
}
