#include "console.h"
#include "console_args.h"
#include "console_commands.h"
#include "console_session.h"
#include "el0_layout.h"
#include "terminal.h"



void cmd_terminal(const char *args) {
  if (console_arg_word(&args, "console")) {
    unsigned int id = 0;
    bool valid = true;
    bool usb_policy = false, memory_observation = false;
    bool irq_control = false, audit_control = false;
    bool midi_policy = false, msi_control = false, usb_hardware = false;
    bool midi_provision = false;
    console_arg_uint(&args, &id); // Optional ID only before grant options.
    while (!console_arg_end(args)) {
      if (!usb_policy && console_arg_word(&args, "usb-policy"))
        usb_policy = true;
      else if (!usb_hardware && console_arg_word(&args, "usb-hardware"))
        usb_hardware = true;
      else if (!midi_provision && console_arg_word(&args, "midi-provision"))
        midi_provision = true;
      else if (!midi_policy && console_arg_word(&args, "midi-policy"))
        midi_policy = true;
      else if (!msi_control && console_arg_word(&args, "msi-control"))
        msi_control = true;
      else if (!memory_observation && console_arg_word(&args, "memory-observe"))
        memory_observation = true;
      else if (!irq_control && console_arg_word(&args, "irq-control"))
        irq_control = true;
      else if (!audit_control && console_arg_word(&args, "audit-control"))
        audit_control = true;
      else {
        valid = false;
        break;
      }
    }
    if (!valid || id >= EL0_CONTEXT_COUNT || !console_arg_end(args)) {
      console_puts("Usage: terminal console [0|1] [usb-policy] [memory-observe] [irq-control] [audit-control] [midi-policy] [msi-control] [usb-hardware] [midi-provision]\n");
      return;
    }
    switch (console_session_launch(id, usb_policy, memory_observation,
        irq_control, audit_control, midi_policy, msi_control, usb_hardware, midi_provision)) {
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
      case CONSOLE_SESSION_MIDI_POLICY_GRANT_FAILED:
        console_puts("Cannot grant console MIDI attachment policy authority.\n");
        break;
      case CONSOLE_SESSION_USB_HARDWARE_GRANT_FAILED:
        console_puts("Cannot grant USB hardware administration authority.\n");
        break;
      case CONSOLE_SESSION_MIDI_PROVISION_GRANT_FAILED:
        console_puts("Cannot grant MIDI provisioning authority.\n");
        break;
      case CONSOLE_SESSION_MSI_GRANT_FAILED:
        console_puts("Cannot grant console MSI configuration authority.\n");
        break;
      case CONSOLE_SESSION_CONTROL_GRANT_FAILED:
        console_puts("Cannot grant console architectural control authority.\n");
        break;
      case CONSOLE_SESSION_OBSERVATION_GRANT_FAILED:
        console_puts("Cannot grant console memory observation authority.\n");
        break;
    }
    return;
  }
  if (console_arg_command(&args, "recovery")) {
    // Temporary EL1 editor policy; deliberately absent from the public ABI.
    console_printf("Recovery guard: %s; guard bytes: %u\n",
        console_recovery_active() ? "Yes" : "No", console_recovery_discards());
    return;
  }
  console_puts("Usage: terminal recovery | console [0|1] [usb-policy] "
      "[memory-observe] [irq-control] [audit-control] [midi-policy] [msi-control] [usb-hardware] [midi-provision]\n"
      "Ownership observations: EL0 terminal.\n");
}
