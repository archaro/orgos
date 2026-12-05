#include <stdbool.h>
#include <stdint.h>

#include "console.h"
#include "console_args.h"
#include "console_midi.h"
#include "console_midi_internal.h"
#include "xhci_transfer.h"
#include "usb_midi_rx.h"
#include "midi_auto.h"
#include "midi_input.h"
#include "midi_output.h"

static const char *midi_rx_state_name(usb_midi_rx_state_t state) {
  switch (state) {
    case USB_MIDI_RX_IDLE: return "Idle";
    case USB_MIDI_RX_RUNNING: return "Running";
    case USB_MIDI_RX_DISCONNECTED: return "Disconnected";
    case USB_MIDI_RX_FAILED: return "Failed";
    default: return "Unknown";
  }
}

static void cmd_midi_rx(const char *args) {
  if (console_arg_word(&args, "status")) {
    uint32_t generation = 0U;
    if (!console_arg_generation(args, &generation)) {
      console_puts("Usage: midi rx status <generation>\n");
      return;
    }
    usb_midi_rx_info_t info = {0};
    if (!usb_midi_rx_get_info(generation, &info)) {
      console_puts("MIDI receiver unavailable.\n");
      return;
    }
    console_printf("MIDI receiver (generation %u):\n",
        (unsigned int)generation);
    console_printf("  State      : %s\n", midi_rx_state_name(info.state));
    console_printf("  Slot       : %u\n", (unsigned int)info.slot_id);
    console_printf("  IN cables  : %u\n", (unsigned int)info.cables);
    console_printf("  Transfers  : %llu\n",
        (unsigned long long)info.transfers);
    console_printf("  Events     : %llu\n", (unsigned long long)info.events);
    console_printf("  Rejected   : %llu\n",
        (unsigned long long)info.rejected);
    console_printf("  Idle policy: %s\n",
        info.discard_unclaimed ? "Discard" : "Retain");
    console_printf("  Idle drops : %llu\n",
        (unsigned long long)info.unclaimed_dropped);
    console_printf("  Staged     : %u\n", info.staged);
    console_printf("  Queue      : %u / %u\n",
        info.queue_depth, USB_MIDI_RX_QUEUE_CAPACITY);
    console_printf("  Queue peak : %u\n", info.queue_peak);
    xhci_bulk_in_stream_stats_t hw = {0};
    if (xhci_bulk_in_stream_get_stats(info.slot_id, &hw)) {
      console_printf("  HW queue   : %u / %u\n",
          hw.queue_depth, XHCI_BULK_IN_QUEUE_CAPACITY);
      console_printf("  HW peak    : %u\n", hw.queue_peak);
      console_printf("  HW pauses  : %u\n", hw.pauses);
      console_printf("  HW paused  : %s\n", hw.paused ? "Yes" : "No");
      console_printf("  HW failed  : %s\n", hw.failed ? "Yes" : "No");
    }
  } else {
    console_puts("Usage: midi rx status <generation>\n");
  }
}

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

static void cmd_midi_input(const char *args) {
  if (console_arg_command(&args, "selftest")) {
    bool passed = midi_input_backpressure_selftest();
    console_printf("MIDI input FIFO overflow: %s\n", passed ? "PASS" : "FAIL");
    return;
  } else if (console_arg_word(&args, "status")) {
    uint32_t generation = 0U;
    if (!console_arg_generation(args, &generation)) {
      console_puts("Usage: midi input status <generation>\n");
      return;
    }
    midi_input_info_t info = {0};
    if (!midi_input_get_info(generation, &info)) {
      console_puts("MIDI input unavailable.\n");
      return;
    }
    console_printf("MIDI input (generation %u):\n", (unsigned int)generation);
    console_printf("  Attached    : %s\n", info.attached ? "Yes" : "No");
    console_printf("  Lost        : %s\n", info.lost ? "Yes" : "No");
    console_printf("  Selection   : %s\n",
        info.port_filtered ? "Opened ports" : "All cables");
    if (info.port_filtered)
      console_printf("  Open mask   : 0x%04x\n",
        (unsigned int)info.open_cables);
    console_printf("  Unclaimed   : %llu packets\n",
        (unsigned long long)info.unclaimed_packets);
    console_printf("  Cables      : %u\n", (unsigned int)info.cables);
    console_printf("  Packets     : %llu\n",
        (unsigned long long)info.packets);
    console_printf("  Malformed   : %llu\n",
        (unsigned long long)info.malformed);
    console_printf("  Short       : %llu\n",
        (unsigned long long)info.short_messages);
    console_printf("  SysEx begin : %llu\n",
        (unsigned long long)info.sysex_begins);
    console_printf("  SysEx bytes : %llu\n",
        (unsigned long long)info.sysex_bytes);
    console_printf("  SysEx end   : %llu\n",
        (unsigned long long)info.sysex_ends);
    console_printf("  SysEx abort : %llu\n",
        (unsigned long long)info.sysex_aborts);
    console_printf("  Queue       : %u / %u\n",
        info.queue_depth, MIDI_INPUT_QUEUE_CAPACITY * info.cables);
    console_printf("  Queue peak  : %u\n", info.queue_peak);
    console_printf("  Pending end : %u aborts\n", info.pending_aborts);
    console_printf("  FIFO losses : %llu\n", (unsigned long long)info.fifo_losses);
    for (unsigned int cable = 0U; cable < info.cables; cable++) {
      const midi_input_cable_info_t *c = &info.cable[cable];
      console_printf("  Cable %u: queue %u / %u, lost %s, "
          "overflow %llu, dropped %llu\n", cable, c->queue_depth,
          MIDI_INPUT_QUEUE_CAPACITY, c->data_lost ? "Yes" : "No",
          (unsigned long long)c->overflow_packets, (unsigned long long)c->dropped_packets);
    }
    console_printf("  Closed drop : %llu events\n",
        (unsigned long long)info.closed_events);
    if (!info.have_last)
      return;
    console_printf("  Last cable  : %u\n", (unsigned int)info.last_cable);
    console_puts("  Last event:\n");

    midi_console_emit(&info.last);
  } else {
    console_puts("Usage: midi input [status <generation> | selftest]\n");
    return;
  }
}

static const char *midi_output_state_name(midi_output_state_t state) {
  switch (state) {
    case MIDI_OUTPUT_IDLE: return "Idle";
    case MIDI_OUTPUT_RUNNING: return "Running";
    case MIDI_OUTPUT_STOPPED: return "Stopped";
    case MIDI_OUTPUT_DISCONNECTED: return "Disconnected";
    case MIDI_OUTPUT_FAILED: return "Failed";
    default: return "Unknown";
  }
}

static void cmd_midi_output(const char *args) {
  if (console_arg_command(&args, "losses")) {
    midi_output_loss_info_t info = {0};
    if (!midi_output_loss_get_info(&info)) {
      console_puts("MIDI output loss statistics unavailable.\n");
      return;
    }

    console_puts("MIDI output loss accounting:\n");
    console_printf("  Loss events       : %u\n", info.loss_events);
    console_printf("  Not submitted     : %llu\n",
        (unsigned long long)info.not_submitted);
    console_printf("  Unconfirmed       : %llu\n",
        (unsigned long long)info.submitted_unconfirmed);
    console_printf("  Invariant faults  : %u\n", info.invariant_violations);
    if (info.loss_events != 0U) {
      console_printf("  Last generation   : %u\n", info.last_generation);
      console_printf("  Last state        : %s\n",
          midi_output_state_name(info.last_state));
      console_printf("  Last error        : %u\n", info.last_error);
      console_printf("  Last not submitted: %u\n", info.last_not_submitted);
      console_printf("  Last unconfirmed  : %u\n",
          info.last_submitted_unconfirmed);
    }
    return;
  }
  if (console_arg_word(&args, "status")) {
    uint32_t generation = 0U;
    if (!console_arg_generation(args, &generation)) {
      console_puts("Usage: midi output status <generation>\n");
      return;
    }
    midi_output_info_t info = {0};
    if (!midi_output_get_info(generation, &info)) {
      console_puts("MIDI output unavailable.\n");
      return;
    }
    console_printf("MIDI output (generation %u):\n", (unsigned int)generation);
    console_printf("  State       : %s\n", midi_output_state_name(info.state));
    console_printf("  Slot        : %u\n", (unsigned int)info.slot_id);
    console_printf("  OUT cables  : %u\n", (unsigned int)info.cables);
    console_printf("  Accepted    : %llu\n", (unsigned long long)info.accepted);
    console_printf("  Confirmed   : %llu\n", (unsigned long long)info.confirmed);
    console_printf("  Transfers   : %llu\n", (unsigned long long)info.transfers);
    console_printf("  Failures    : %llu\n", (unsigned long long)info.failures);
    console_printf("  Queue       : %u / %u\n",
        info.queue_depth, MIDI_OUTPUT_QUEUE_CAPACITY);
    console_printf("  Queue peak  : %u\n", info.queue_peak);
    console_printf("  In flight   : %u packets\n", info.in_flight);
    console_printf("  Full rejects: %llu\n",
        (unsigned long long)info.full_rejections);
    console_printf("  Last error  : %u\n", (unsigned int)info.last_error);
    console_printf("  SysEx active: %s\n", info.sysex_active ? "Yes" : "No");
    if (info.sysex_active) {
      console_printf("  SysEx cable : %u\n", (unsigned int)info.sysex_cable);
      console_printf("  SysEx staged: %u bytes\n",
          (unsigned int)info.sysex_staged);
    }
    console_printf("  SysEx starts: %llu\n",
        (unsigned long long)info.sysex_started);
    console_printf("  SysEx ends  : %llu\n",
        (unsigned long long)info.sysex_completed);
    console_printf("  SysEx data  : %llu bytes\n",
        (unsigned long long)info.sysex_payload_bytes);
    return;
  }
  console_puts("Usage: midi output [status <generation> | losses]\n");
  return;
}

void console_midi_command(const char *args) {
  if (console_arg_word(&args, "rx")) {
    cmd_midi_rx(args);
    return;
  }
  if (console_arg_word(&args, "auto")) {
    cmd_midi_auto(args);
    return;
  }
  if (console_arg_word(&args, "input")) {
    cmd_midi_input(args);
    return;
  }
  if (console_arg_word(&args, "output")) {
    cmd_midi_output(args);
    return;
  }
  if (console_arg_word(&args, "port")) {
    cmd_midi_port(args);
    return;
  }
  console_puts("Usage: midi [rx | auto | input | output | port]\n");
}

