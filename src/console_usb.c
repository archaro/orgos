#include <stdint.h>
#include <stdbool.h>
#include "console.h"
#include "console_args.h"
#include "console_commands.h"
#include "console_usb_internal.h"
#include "xhci.h"
#include "usb.h"

static void cmd_usb_test(const char *args) {
  if (console_arg_command(&args, "ep0match")) {
    cmd_usb_test_ep0match();
    return;
  }
  if (console_arg_command(&args, "ep0late")) {
    console_printf("EP0 late completion: %s\n",
        xhci_ep0_late_selftest() ? "PASS" : "FAILED");
    return;
  }
  if (console_arg_command(&args, "ep0recovery")) {
    console_printf("EP0 recovery classification: %s\n",
        xhci_ep0_recovery_selftest() ? "PASS" : "FAILED");
    return;
  }
  if (console_arg_command(&args, "stopout")) {
    console_printf("Bulk OUT stop reconciliation: %s\n",
        xhci_bulk_out_stop_selftest() ?  "PASS" : "FAILED");
    return;
  }
  if (console_arg_command(&args, "faultpaths")) {
    console_printf("xHCI cancellation fault paths: %s\n",
        xhci_cancellation_fault_selftest() ? "PASS" : "FAILED");
    console_printf("USB lifecycle fault paths: %s\n",
        usb_lifecycle_fault_selftest() ? "PASS" : "FAILED");
    return;
  }
  if (console_arg_command(&args, "noops")) {
    cmd_usb_test_noops();
    return;
  }
  if (console_arg_word(&args, "midiout")) {
    cmd_usb_test_midiout(args);
    return;
  }
  if (console_arg_word(&args, "midiwrap")) {
    cmd_usb_test_midiwrap(args);
    return;
  }
  if (console_arg_word(&args, "midiin")) {
    cmd_usb_test_midiin(args);
    return;
  }
  if (console_arg_word(&args, "midiasync")) {
    cmd_usb_test_midiasync(args);
    return;
  }
  if (console_arg_command(&args, "routefault")) {
    console_printf("xHCI completion routing: %s\n",
        xhci_route_fault_selftest() ?  "PASS" : "FAILED");
    return;
  }
  if (console_arg_command(&args, "disablefault")) {
    console_printf("Disable Slot ownership: %s\n",
        xhci_disable_fault_selftest() ? "PASS" : "FAILED");
    console_printf("Lifecycle failure isolation: %s\n",
        usb_lifecycle_disable_fault_selftest() ? "PASS" : "FAILED");
    return;
  }
  console_puts(
      "Usage: usb test [ep0match | ep0late | ep0recovery | stopout | "
      "faultpaths | routefault | disablefault | noops | midiout | "
      "midiwrap | midiin | midiasync]\n");
  return;
}

void cmd_usb(const char *args) {
  // The VL805 is configured at boot. Subcommands inspect
  // controller state and exercise explicit diagnostics.
  if (console_arg_word(&args, "topology")) {
    if (console_arg_end(args)) {
      cmd_usb_topology(false);
      return;
    }
    if (console_arg_command(&args, "detail")) {
      cmd_usb_topology(true);
      return;
    }
    console_puts("Usage: usb topology [detail]\n");
    return;
  }
  if (console_arg_word(&args, "hubirq")) {
    if (console_arg_end(args)) {
      cmd_usb_hubirq();
      return;
    }
    console_puts("Usage: usb hubirq\n");
    return;
  }
  if (console_arg_word(&args, "auto")) {
    cmd_usb_auto(args);
    return;
  }
  if (console_arg_word(&args, "recover")) {
    if (console_arg_word(&args, "status")) {
      cmd_usb_recover_status(args);
      return;
    }
    cmd_usb_recover(args);
    return;
  }
  if (console_arg_word(&args, "lifecycle")) {
    if (console_arg_word(&args, "status")) {
      cmd_usb_lifecycle_status(args);
      return;
    }
    if (console_arg_word(&args, "port")) {
      cmd_usb_lifecycle_port(args);
      return;
    }
    console_puts("Usage: usb lifecycle "
        "[status <generation> | port <generation>]\n");
    return;
  }
  if (console_arg_command(&args, "resources")) {
    cmd_usb_resources();
    return;
  }
  if (console_arg_word(&args, "transfers")) {
    cmd_usb_transfers(args);
    return;
  }
  if (console_arg_word(&args, "changes")) {
    if (console_arg_end(args)) {
      cmd_usb_changes();
      return;
    }
    if (console_arg_command(&args, "status")) {
      cmd_usb_changes();
      return;
    }
    if (console_arg_command(&args, "dump")) {
      cmd_usb_changes_dump();
      return;
    }
    console_puts("Usage: usb changes [status | dump]\n");
    return;
  }
  if (console_arg_command(&args, "devices")) {
    cmd_usb_devices();
    return;
  }
  if (console_arg_word(&args, "enumerate")) {
    cmd_usb_enumerate(args);
    return;
  }
  if (console_arg_word(&args, "enumstate")) {
    cmd_usb_enumstate(args);
    return;
  }
  if (console_arg_command(&args, "hubports")) {
    cmd_usb_hubports();
    return;
  }
  if (console_arg_command(&args, "events")) {
    cmd_usb_events();
    return;
  }
  if (console_arg_word(&args, "test")) {
    cmd_usb_test(args);
    return;
  }
  if (console_arg_command(&args, "state")) {
    cmd_usb_state();
    return;
  }
  if (!console_arg_end(args)) {
    console_puts(
        "Usage: usb [state | events | changes | devices | topology | "
        "test | recover | transfers | resources | auto | hubirq | "
        "lifecycle | hubports | enumerate | enumstate]\n");
    return;
  }

  cmd_usb_capabilities();
}

