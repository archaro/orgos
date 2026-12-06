#include "console.h"
#include "console_args.h"
#include "console_midi.h"
#include "console_midi_internal.h"
#include "midi_input.h"
#include "midi_ports.h"
#include "midi_ports_usb.h"
#include "usb_midi_rx.h"

static int midi_hex_digit(char c) {
  if (c >= '0' && c <= '9')
    return c - '0';

  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;

  if (c >= 'A' && c <= 'F')
    return c - 'A' + 10;

  return -1;
}

static bool midi_next_hex_byte(const char **input,
    uint8_t *value) {

  if (!input || !*input || !value)
    return false;

  const char *p = *input;

  while (*p == ' ' || *p == '\t')
    p++;

  int high = midi_hex_digit(p[0]);

  if (high < 0)
    return false;

  int low = midi_hex_digit(p[1]);

  if (low < 0)
    return false;

  if (p[2] != '\0' && p[2] != ' ' && p[2] != '\t')
    return false;

  *value = (uint8_t)((high << 4) | low);
  *input = p + 2;

  return true;
}

static bool midi_console_short_message(const char *args,
    midi_short_message_t *message) {

  if (!message)
    return false;

  uint8_t bytes[3] = {0};
  unsigned int count = 0U;

  while (!console_arg_end(args)) {
    if (count == 3U || !midi_next_hex_byte(&args, &bytes[count]))
      return false;

    count++;
  }

  if (count == 0U)
    return false;

  *message = (midi_short_message_t){
    .status = bytes[0],
    .length = (uint8_t)count
  };

  if (count > 1U)
    message->data[0] = bytes[1];

  if (count > 2U)
    message->data[1] = bytes[2];

  return true;
}

static const char *midi_port_state_name(midi_port_state_t state) {
  switch (state) {
    case MIDI_PORT_UNBOUND: return "Unbound";
    case MIDI_PORT_BOUND: return "Bound";
    case MIDI_PORT_AMBIGUOUS: return "Ambiguous";
    default: return "Unknown";
  }
}

static const char *midi_port_direction_name(
    midi_port_direction_t direction) {
  return direction == MIDI_PORT_IN ? "IN" : "OUT";
}

static midi_port_handle_t console_handles[MIDI_PORT_CAPACITY];

midi_status_t console_midi_generate_start(unsigned int port,
    unsigned int count, unsigned int rate, uint64_t *run) {
  if (!run)
    return MIDI_STATUS_INVALID_ARGUMENT;
  *run = 0;
  if (!port || port > MIDI_PORT_CAPACITY)
    return MIDI_STATUS_INVALID_ARGUMENT;
  return console_midi_generate_start_handle(&console_handles[port - 1U],
      count, rate, run);
}

static midi_port_handle_t *console_port_handle(unsigned int id) {
  return id >= 1U && id <= MIDI_PORT_CAPACITY ? &console_handles[id - 1U] : NULL;
}

static void midi_port_print(const midi_port_info_t *info) {
  console_printf("MIDI port %u:\n", info->id);
  console_printf("  Direction  : %s\n",
      midi_port_direction_name(info->key.direction));
  console_printf("  State      : %s\n", midi_port_state_name(info->state));
  console_printf("  Root port  : %u\n", (unsigned int)info->key.root_port);
  console_printf("  Hub port   : %u\n", (unsigned int)info->key.hub_port);
  console_printf("  VID:PID    : %04x:%04x\n",
      (unsigned int)info->key.vendor_id, (unsigned int)info->key.product_id);
  console_printf("  Cable      : %u\n", (unsigned int)info->key.cable);
  if (info->state == MIDI_PORT_BOUND) {
    console_printf("  Generation : %u\n", (unsigned int)info->generation);
    console_printf("  Slot       : %u\n", (unsigned int)info->slot_id);
  }
  midi_port_lifecycle_info_t lifecycle = {0};
  if (midi_port_lifecycle_get_info(info->id, &lifecycle) != MIDI_STATUS_OK)
    return;
  console_printf("  Opened gen : %u\n",
      (unsigned int)lifecycle.opened_generation);
  console_printf("  Retired    : %u events\n", lifecycle.retired_depth);
  console_printf("  Lost events: %llu\n",
      (unsigned long long)lifecycle.retired_dropped);
  console_printf("  Missed retirements: %llu\n",
      (unsigned long long)lifecycle.retirement_missed);
  console_printf("  Changes    : %u pending\n", lifecycle.pending_changes);
  console_printf("  Lost changes: %llu\n",
      (unsigned long long)lifecycle.changes_dropped);
  midi_port_handle_info_t handle = {0};
  if (midi_port_get_handle_info(console_port_handle(info->id), &handle) !=
      MIDI_STATUS_OK)
    return;
  console_printf("  Handle      : %s\n", midi_status_name(handle.status));
  console_printf("  Handle gen  : %u\n", handle.handle.generation);
  console_printf("  Handle retired: %u events\n", handle.retired_depth);
  if (handle.service_present) {
    console_printf("  Service queue: %u / %u\n",
        handle.service_queue_depth, handle.service_queue_capacity);
    console_printf("  Service pending aborts: %u\n", handle.service_pending_aborts);
    console_printf("  Service in flight: %u\n", handle.service_in_flight);
    if (handle.handle.direction == MIDI_PORT_IN) {
      console_printf("  Cable queue : %u / %u\n", handle.cable_queue_depth,
          handle.cable_queue_capacity);
      console_printf("  Cable lost  : %s, overflow %llu, dropped %llu\n",
          handle.cable_data_lost ? "Yes" : "No",
          (unsigned long long)handle.cable_overflow_packets,
          (unsigned long long)handle.cable_dropped_packets);
    }
  }
}

static midi_port_sysex_t console_sysex[MIDI_PORT_CAPACITY];

static bool midi_sysex_port_id(const char **args, unsigned int *id) {
  return console_arg_uint(args, id) &&
      *id >= 1U && *id <= MIDI_PORT_CAPACITY;
}

static void cmd_midi_port_sysex(const char *args) {
  const char *p = args;
  unsigned int id = 0U;

  if (console_arg_word(&p, "begin")) {
    if (!midi_sysex_port_id(&p, &id) || !console_arg_end(p))
      goto usage;

    midi_port_sysex_t *session = &console_sysex[id - 1U];

    midi_status_t started = midi_port_sysex_begin(console_port_handle(id), session);

    console_printf("MIDI port %u SysEx: %s\n",
        id, midi_status_name(started));
    return;
  }

  if (console_arg_word(&p, "write")) {
    if (!midi_sysex_port_id(&p, &id) || console_arg_end(p))
      goto usage;

    const char *probe = p;
    uint8_t byte = 0U;
    unsigned int total = 0U;

    // Validate all bytes before accepting any.
    while (!console_arg_end(probe)) {
      if (!midi_next_hex_byte(&probe, &byte) || byte >= 0x80U) {
        console_puts("SysEx payload requires "
            "seven-bit hexadecimal bytes.\n");
        return;
      }
      total++;
    }

    midi_port_sysex_t *session = &console_sysex[id - 1U];
    unsigned int accepted = 0U;

    midi_status_t status = MIDI_STATUS_OK;
    while (!console_arg_end(p)) {
      if (!midi_next_hex_byte(&p, &byte)) {
        status = MIDI_STATUS_INVALID_ARGUMENT;
        break;
      }
      status = midi_port_sysex_write(session, byte);
      if (status != MIDI_STATUS_OK)
        break;
      accepted++;
    }

    console_printf("MIDI port %u SysEx: "
        "%u / %u bytes accepted (%s)\n", id, accepted, total,
        midi_status_name(status));

    if (accepted != total)
      console_puts("Retry from the first unaccepted byte, "
          "or cancel the session.\n");

    return;
  }

  if (console_arg_word(&p, "end")) {
    if (!midi_sysex_port_id(&p, &id) || !console_arg_end(p))
      goto usage;

    midi_status_t ended = midi_port_sysex_end(&console_sysex[id - 1U]);

    console_printf("MIDI port %u SysEx end: %s\n",
        id, midi_status_name(ended));
    return;
  }

  if (console_arg_word(&p, "cancel")) {
    if (!midi_sysex_port_id(&p, &id) || !console_arg_end(p))
      goto usage;

    midi_status_t cancelled = midi_port_sysex_cancel(&console_sysex[id - 1U]);
    console_printf("MIDI port %u SysEx: %s\n",
        id, midi_status_name(cancelled));
    return;
  }

  if (console_arg_word(&p, "status")) {
    if (!midi_sysex_port_id(&p, &id) || !console_arg_end(p))
      goto usage;

    const midi_port_sysex_t *session = &console_sysex[id - 1U];
    midi_port_sysex_info_t info = {0};
    midi_status_t status = midi_port_sysex_get_info(session, &info);
    if (status != MIDI_STATUS_OK) {
      console_printf("MIDI port %u SysEx status: %s\n", id,
          midi_status_name(status));
      return;
    }
    console_printf("MIDI port %u SysEx session:\n", id);
    console_printf("  Status     : %s\n", midi_status_name(info.status));
    console_printf("  Claim present: %s\n", info.claim_present ? "Yes" : "No");
    console_printf("  Staged     : %u bytes\n", info.staged);
    console_printf("  Fragments  : %u\n", info.fragments);
    console_printf("  Active     : %s\n", session->active ? "Yes" : "No");
    if (session->active) {
      console_printf("  Generation : %u\n",
          (unsigned int)session->generation);
      console_printf("  Cable      : %u\n", (unsigned int)session->cable);
      console_printf("  Claim      : %u\n", (unsigned int)session->claim);
    }
    return;
  }

usage:
  console_puts("Usage: midi port sysex "
      "[begin | end | cancel | status] <id>\n"
      "       midi port sysex write "
      "<id> <hh> [hh ...]\n");
}

typedef enum {
  VERIFY_NO_FAILURE,
  VERIFY_DISCONNECTED,
  VERIFY_STALE_HANDLE,
  VERIFY_READ_FAILED
} midi_verify_failure_t;

typedef struct {
  bool active;
  bool automatic;
  bool running;
  unsigned int port;
  uint32_t generation;
  midi_port_handle_t handle;
  unsigned int expected_count;
  uint64_t observed;
  uint64_t mismatches;
  uint64_t first_position; // One-based event position; zero means none.
  uint8_t first_expected;
  midi_port_event_t first_actual;
  midi_verify_failure_t failure;
  midi_status_t terminal_status;
} midi_port_verify_t;

static midi_port_verify_t port_verify;

console_midi_progress_t console_midi_progress(void) {
  console_midi_progress_t progress = {
    .receiving = port_verify.active && port_verify.automatic &&
        port_verify.running && port_verify.terminal_status == MIDI_STATUS_OK,
    .received = port_verify.observed, .mismatches = port_verify.mismatches,
    .expected = port_verify.expected_count
  };
  console_midi_generate_progress(&progress);
  return progress;
}

static void midi_verify_fail(midi_status_t status) {
  port_verify.running = false;
  port_verify.terminal_status = status;
  port_verify.failure = VERIFY_READ_FAILED;
  if (status == MIDI_STATUS_DISCONNECTED) {
    midi_port_info_t current = {0};
    midi_status_t found = midi_port_get_info(port_verify.port, &current);
    if (found == MIDI_STATUS_OK && current.state != MIDI_PORT_BOUND)
      port_verify.failure = VERIFY_DISCONNECTED;
    else if (found == MIDI_STATUS_OK || found == MIDI_STATUS_NOT_DEFINED)
      port_verify.failure = VERIFY_STALE_HANDLE;
  }
}

static bool midi_verify_check_handle(void) {
  midi_port_handle_info_t info = {0};
  midi_status_t status = midi_port_get_handle_info(&port_verify.handle, &info);
  if (status == MIDI_STATUS_OK)
    status = info.status;
  if (status == MIDI_STATUS_OK)
    return true;
  midi_verify_fail(status);
  return false;
}

// Consume only through the original application's capability. EMPTY is
// ordinary idle input; any other read failure freezes this run permanently.
static unsigned int midi_verify_drain(unsigned int limit) {
  if (!port_verify.running || !midi_verify_check_handle())
    return 0U;
  unsigned int drained = 0U;
  while (drained < limit) {
    midi_port_event_t received = {0};
    midi_status_t status = midi_port_read(&port_verify.handle, &received);
    if (status == MIDI_STATUS_EMPTY)
      break;
    if (status != MIDI_STATUS_OK) {
      midi_verify_fail(status);
      break;
    }
    // Test pattern: CC 102 on channel 16; values cycle 0 through 127.
    uint8_t expected = (uint8_t)(port_verify.observed & 0x7fU);
    if (received.generation != port_verify.generation ||
        received.event.type != MIDI_STREAM_SHORT ||
        received.event.message.length != 3U ||
        received.event.message.status != 0xbfU ||
        received.event.message.data[0] != 0x66U ||
        received.event.message.data[1] != expected) {
      if (port_verify.mismatches == 0U) {
        port_verify.first_position = port_verify.observed + 1U;
        port_verify.first_expected = expected;
        port_verify.first_actual = received;
      }
      port_verify.mismatches++;
    }
    port_verify.observed++;
    drained++;
  }
  return drained;
}

void console_midi_service(void) {
  if (port_verify.active && port_verify.automatic && port_verify.running)
    (void)midi_verify_drain(32U);
  console_midi_generate_service();
}

static const char *midi_verify_result(void) {
  switch (port_verify.failure) {
    case VERIFY_DISCONNECTED: return "DISCONNECTED";
    case VERIFY_STALE_HANDLE: return "STALE HANDLE";
    case VERIFY_READ_FAILED: return "READ FAILED";
    default: break;
  }
  if (port_verify.mismatches != 0U || port_verify.observed > port_verify.expected_count)
    return "FAIL";
  // An automatic run must continue looking for extras until explicitly
  // stopped. Manual status retains its existing exact-count PASS behaviour.
  if (port_verify.automatic && port_verify.running)
    return "RUNNING";
  return port_verify.observed == port_verify.expected_count ? "PASS" : "INCOMPLETE";
}

static void midi_verify_print_status(void) {
  console_printf("MIDI receive verification:\n Result     : %s\n"
      " Port       : %u\n Generation : %u\n"
      " Observed   : %llu / %u\n Mismatches : %llu\n"
      " Mode       : %s\n State      : %s\n",
      midi_verify_result(), port_verify.port, port_verify.generation,
      (unsigned long long)port_verify.observed, port_verify.expected_count,
      (unsigned long long)port_verify.mismatches,
      port_verify.automatic ? "AUTO" : "MANUAL",
      port_verify.running ? "RUNNING" :
          (port_verify.failure == VERIFY_NO_FAILURE ? "STOPPED" : "TERMINATED"));
  if (port_verify.failure != VERIFY_NO_FAILURE)
    console_printf(" Read status: %s\n", midi_status_name(port_verify.terminal_status));
  if (port_verify.first_position != 0U) {
    const midi_port_event_t *actual = &port_verify.first_actual;
    console_printf(" First mismatch: event %llu (1-based), expected CC 102 value %u\n"
        " Actual     : port %u, generation %u, type %u, length %u, "
        "message %02x %02x %02x, event byte %02x\n",
        (unsigned long long)port_verify.first_position,
        (unsigned int)port_verify.first_expected, actual->port, actual->generation,
        (unsigned int)actual->event.type, (unsigned int)actual->event.message.length,
        (unsigned int)actual->event.message.status,
        (unsigned int)actual->event.message.data[0],
        (unsigned int)actual->event.message.data[1], (unsigned int)actual->event.byte);
  }
}

static void cmd_midi_port_verify(const char *args) {
  const char *p = args;

  if (console_arg_word(&p, "start")) {
    unsigned int id = 0U;
    unsigned int count = 0U;
    if (!console_arg_uint(&p, &id) || !console_arg_uint(&p, &count) ||
        id == 0U || id > MIDI_PORT_CAPACITY || count == 0U)
      goto usage;
    bool automatic = console_arg_word(&p, "auto");
    if (!console_arg_end(p))
      goto usage;

    midi_port_info_t port = {0};
    midi_port_lifecycle_info_t life = {0};
    midi_port_handle_info_t opened = {0};
    const midi_port_handle_t *handle = console_port_handle(id);
    if (midi_port_get_info(id, &port) != MIDI_STATUS_OK ||
        midi_port_lifecycle_get_info(id, &life) != MIDI_STATUS_OK ||
        port.state != MIDI_PORT_BOUND || port.key.direction != MIDI_PORT_IN ||
        life.opened_generation != port.generation ||
        midi_port_get_handle_info(handle, &opened) != MIDI_STATUS_OK ||
        opened.status != MIDI_STATUS_OK) {
      console_puts("Open a bound MIDI IN port first.\n");
      return;
    }

    midi_input_info_t input = {0};
    usb_midi_rx_info_t rx = {0};
    if (!midi_input_get_info(port.generation, &input) ||
        !usb_midi_rx_get_info(port.generation, &rx) || !input.attached ||
        input.queue_depth != 0U || input.pending_aborts != 0U ||
        life.retired_depth != 0U || rx.queue_depth != 0U || rx.staged != 0U) {
      console_puts("Input queues must be empty first.\n");
      return;
    }
    port_verify = (midi_port_verify_t){
      .active = true, .automatic = automatic, .running = true,
      .port = id, .generation = port.generation, .handle = *handle,
      .expected_count = count
    };
    console_printf("MIDI receive verification: ARMED\n"
        "  Port       : %u\n  Generation : %u\n  Expected   : %u\n",
        id, port.generation, count);
    if (automatic)
      console_puts("Automatic draining enabled. Stop only after the sender has finished.\n");
    return;
  }

  if (console_arg_word(&p, "drain")) {
    unsigned int limit = 64U;
    if (!console_arg_end(p) && (!console_arg_uint(&p, &limit) ||
        !console_arg_end(p) || limit == 0U || limit > 64U))
      goto usage;
    if (!port_verify.active) {
      console_puts("No receive verification armed.\n");
      return;
    }
    if (port_verify.automatic && port_verify.running) {
      console_puts("Manual drain unavailable while automatic verification is running.\n");
      return;
    }
    if (!port_verify.running) {
      console_puts("Verification is stopped; start a new run or reset.\n");
      return;
    }
    unsigned int drained = midi_verify_drain(limit);
    console_printf("MIDI receive verification:\n"
        "  Drained    : %u\n Observed   : %llu / %u\n Mismatches : %llu\n",
        drained, (unsigned long long)port_verify.observed, port_verify.expected_count,
        (unsigned long long)port_verify.mismatches);
    return;
  }

  if (console_arg_command(&p, "stop")) {
    if (!port_verify.active) {
      console_puts("No receive verification armed.\n");
      return;
    }
    if (port_verify.running) {
      (void)midi_verify_check_handle();
      port_verify.running = false;
    }
    midi_verify_print_status();
    return;
  }

  if (console_arg_command(&p, "status")) {
    if (!port_verify.active) {
      console_puts("No receive verification armed.\n");
      return;
    }
    if (port_verify.running)
      (void)midi_verify_check_handle();
    midi_verify_print_status();
    return;
  }

  if (console_arg_command(&p, "reset")) {
    port_verify = (midi_port_verify_t){0};
    console_puts("MIDI receive verification: RESET\n");
    return;
  }

usage:
  console_puts("Usage: midi port verify "
      "[start <id> <count> [auto] | drain [1..64] |\n status | stop | reset]\n");
}

void cmd_midi_port(const char *args) {
  const char *p = args;

  if (console_arg_word(&p, "verify")) {
    cmd_midi_port_verify(p);
    return;
  }
  if (console_arg_word(&p, "generate")) {
    console_midi_generate_command(p, console_handles);
    return;
  }
  if (console_arg_word(&p, "sysex")) {
    cmd_midi_port_sysex(p);
    return;
  }
  if (console_arg_command(&p, "list")) {
    unsigned int count = 0U;
    unsigned int cursor = 0U;
    for (;;) {
      midi_port_info_t info = {0};
      midi_status_t status = midi_port_next(&cursor, &info);
      if (status == MIDI_STATUS_EMPTY)
        break;
      if (status != MIDI_STATUS_OK) {
        console_printf("MIDI port discovery: %s\n", midi_status_name(status));
        return;
      }
      console_printf("  %u: %s %u/%u cable %u, %s (gen %u)\n",
          info.id, midi_port_direction_name(info.key.direction),
          (unsigned int)info.key.root_port,
          (unsigned int)info.key.hub_port,
          (unsigned int)info.key.cable,
          midi_port_state_name(info.state),
          (unsigned int)info.generation);
      count++;
    }
    if (count == 0U)
      console_puts("No logical MIDI ports defined.\n");
    return;
  }

  if (console_arg_word(&p, "bind")) {
    unsigned int id = 0U;
    unsigned int generation = 0U;
    unsigned int cable = 0U;
    midi_port_direction_t direction;

    if (!console_arg_uint(&p, &id))
      goto usage;

    if (console_arg_word(&p, "in"))
      direction = MIDI_PORT_IN;
    else if (console_arg_word(&p, "out"))
      direction = MIDI_PORT_OUT;
    else
      goto usage;

    if (!console_arg_uint(&p, &generation) || generation == 0U ||
        !console_arg_uint(&p, &cable) || !console_arg_end(p))
      goto usage;

    bool defined = midi_ports_usb_define(id, direction, generation, cable);
    console_printf("MIDI port %u: %s\n", id,
        defined ? "DEFINED" : "NOT DEFINED");
    return;
  }

  if (console_arg_word(&p, "status")) {
    unsigned int id = 0U;
    if (!console_arg_uint(&p, &id) || !console_arg_end(p))
      goto usage;

    midi_port_info_t info = {0};
    midi_status_t status = midi_port_get_info(id, &info);
    if (status != MIDI_STATUS_OK) {
      console_printf("MIDI port %u status: %s\n", id, midi_status_name(status));
      return;
    }
    midi_port_print(&info);
    return;
  }

  if (console_arg_word(&p, "clear")) {
    unsigned int id = 0U;
    if (!console_arg_uint(&p, &id) || !console_arg_end(p))
      goto usage;
    if (id >= 1U && id <= MIDI_PORT_CAPACITY) {
      midi_port_sysex_t *session = &console_sysex[id - 1U];
      if (session->active) {
        midi_status_t status = midi_port_sysex_cancel(session);
        if (status != MIDI_STATUS_OK) {
          console_printf("MIDI port %u SysEx cancel: %s\n", id,
              midi_status_name(status));
          return;
        }
      }
    }
    midi_status_t cleared = midi_port_undefine(id);
    console_printf("MIDI port %u: %s\n",
        id, midi_status_name(cleared));
    return;
  }

  if (console_arg_word(&p, "open")) {
    unsigned int id = 0U;

    if (!console_arg_uint(&p, &id) ||
        !console_arg_end(p))
      goto usage;

    midi_status_t opened = midi_port_open(id, console_port_handle(id));

    console_printf("MIDI port %u: %s\n",
        id, midi_status_name(opened));
    return;
  }

  if (console_arg_word(&p, "close")) {
    unsigned int id = 0U;

    if (!console_arg_uint(&p, &id) || !console_arg_end(p) ||
        id == 0U || id > MIDI_PORT_CAPACITY)
      goto usage;

    if (console_sysex[id - 1U].active) {
      console_puts("End or cancel SysEx before closing this port.\n");
      return;
    }

    midi_status_t closed = midi_port_close(console_port_handle(id));
    console_printf("MIDI port %u: %s\n", id, midi_status_name(closed));
    return;
  }

  if (console_arg_word(&p, "read")) {
    unsigned int id = 0U;

    if (!console_arg_uint(&p, &id) ||
        !console_arg_end(p))
      goto usage;

    midi_port_event_t received = {0};

    midi_status_t status = midi_port_read(console_port_handle(id), &received);
    if (status != MIDI_STATUS_OK) {
      console_printf("MIDI port %u read: %s\n", id, midi_status_name(status));
      return;
    }

    console_printf("MIDI port %u event (generation %u):\n",
        received.port, (unsigned int)received.generation);

    midi_console_emit(&received.event);
    return;
  }

  if (console_arg_word(&p, "write")) {
    unsigned int id = 0U;

    if (!console_arg_uint(&p, &id))
      goto usage;

    midi_short_message_t message = {0};
    if (!midi_console_short_message(p, &message))
      goto usage;

    midi_status_t queued = midi_port_write(console_port_handle(id), &message);
    console_printf("MIDI port %u: %s\n",
        id, midi_status_name(queued));
    return;
  }


  if (console_arg_word(&p, "change")) {
    unsigned int id = 0U;

    if (!console_arg_uint(&p, &id) ||
        !console_arg_end(p))
      goto usage;

    midi_port_change_t change = {0};

    midi_status_t status = midi_port_next_change(id, &change);
    if (status != MIDI_STATUS_OK) {
      console_printf("MIDI port %u change: %s\n", id, midi_status_name(status));
      return;
    }

    console_printf("MIDI port %u change:\n", change.port);
    console_printf("  Previous : %s (generation %u)\n",
        midi_port_state_name(change.previous),
        (unsigned int)change.previous_generation);
    console_printf("  Current  : %s (generation %u)\n",
        midi_port_state_name(change.current),
        (unsigned int)change.current_generation);
    return;
  }

usage:
  console_puts("Usage: midi port "
      "[list | status <id> | clear <id> | verify | generate |\n"
      "  bind <id> in|out <generation> <cable> |\n"
      "  open <id> | read <id> | change <id> | close <id> |\n"
      "  write <id> <hh> [hh ...] | sysex ...]\n");
}

