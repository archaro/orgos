#include "usb_midi_commands.h"
#include "usb_request_commands.h"
#include "presentation.h"
#include "args.h"
#include <orgos/usb.h>
#include <orgos/midi.h>

typedef enum { SHOWN, STOP, OUTPUT_FAILED } shown_t;
static console_command_result_t finish(shown_t r) {
  return r == OUTPUT_FAILED?COMMAND_OUTPUT_ERROR:COMMAND_CONTINUE;
}
static shown_t unavailable(console_command_output_t out, orgos_observation_call_t call,
    uint32_t result) {
  const char *reason = call.bad_reply?"malformed service reply":
    call.status == SYSCALL_EACCES?"restricted: memory-observe grant required":
    call.status?"service/transport failure":result == OBS_STALE?"STALE identity":
    result == OBS_END?"END":result == OBS_ABSENT?"ABSENT":
    result == OBS_FUTURE?"not yet produced":result == OBS_LOST?"DISPLACED/LOST":
    "unavailable";
  return formatted(out,"  %s\r\n", reason)?STOP:OUTPUT_FAILED;
}
static const char *device_state(uint64_t state) {
  static const char *const names[] = {"DETACHED","DETECTED","ENUMERATING",
    "CONFIGURED","ACTIVE","DISCONNECTING","FAILED"};
  return state<7?names[state]:"unknown";
}
static const char *output_state(uint64_t state) {
  static const char *const names[] = {"IDLE","RUNNING","STOPPED","DISCONNECTED","FAILED"};
  return state<5?names[state]:"unknown";
}

static shown_t print_usb_controller(console_command_output_t out,
    const orgos_usb_controller_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"USB controller (live):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  version: %llu\r\n", (unsigned long long)r->info.version))
    return OUTPUT_FAILED;
  if (!formatted(out,"  max slots: %llu\r\n", (unsigned long long)r->info.max_slots))
    return OUTPUT_FAILED;
  if (!formatted(out,"  max interrupters: %llu\r\n", (unsigned long long)r->info.max_interrupters))
    return OUTPUT_FAILED;
  if (!formatted(out,"  max ports: %llu\r\n", (unsigned long long)r->info.max_ports))
    return OUTPUT_FAILED;
  if (!formatted(out,"  capability bytes: %llu\r\n", (unsigned long long)r->info.capability_bytes))
    return OUTPUT_FAILED;
  if (!formatted(out,"  memory decode: %s\r\n", r->info.memory_decode?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  bus master: %s\r\n", r->info.bus_master?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  halted: %s\r\n", r->info.halted?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  not ready: %s\r\n", r->info.not_ready?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  address 64bit: %s\r\n", r->info.address_64bit?"Yes":"No"))
    return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_usb_controller_raw(console_command_output_t out,
    const orgos_usb_controller_raw_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"USB controller raw (live):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  pci command: %llu\r\n", (unsigned long long)r->info.pci_command))
    return OUTPUT_FAILED;
  if (!formatted(out,"  runtime offset: %llu\r\n", (unsigned long long)r->info.runtime_offset))
    return OUTPUT_FAILED;
  if (!formatted(out,"  doorbell offset: %llu\r\n", (unsigned long long)r->info.doorbell_offset))
    return OUTPUT_FAILED;
  if (!formatted(out,"  command: %llu\r\n", (unsigned long long)r->info.command))
    return OUTPUT_FAILED;
  if (!formatted(out,"  status: %llu\r\n", (unsigned long long)r->info.status))
    return OUTPUT_FAILED;
  if (!formatted(out,"  pagesize: %llu\r\n", (unsigned long long)r->info.pagesize))
    return OUTPUT_FAILED;
  if (!formatted(out,"  config: %llu\r\n", (unsigned long long)r->info.config))
    return OUTPUT_FAILED;
  if (!formatted(out,"  command ring: 0x%016llx\r\n", (unsigned long long)r->info.command_ring))
    return OUTPUT_FAILED;
  if (!formatted(out,"  dcbaa: 0x%016llx\r\n", (unsigned long long)r->info.dcbaa))
    return OUTPUT_FAILED;
  if (!formatted(out,"  hccparams1: 0x%016llx\r\n", (unsigned long long)r->info.hccparams1))
    return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_usb_events(console_command_output_t out,
    const orgos_usb_events_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"USB events (live):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  port changes: %llu\r\n", (unsigned long long)r->info.port_changes))
    return OUTPUT_FAILED;
  if (!formatted(out,"  last port: %llu\r\n", (unsigned long long)r->info.last_port))
    return OUTPUT_FAILED;
  if (!formatted(out,"  command events: %llu\r\n", (unsigned long long)r->info.command_events))
    return OUTPUT_FAILED;
  if (!formatted(out,"  transfer events: %llu\r\n", (unsigned long long)r->info.transfer_events))
    return OUTPUT_FAILED;
  if (!formatted(out,"  read errors: %llu\r\n", (unsigned long long)r->info.read_errors))
    return OUTPUT_FAILED;
  if (!formatted(out,"  unhandled events: %llu\r\n", (unsigned long long)r->info.unhandled_events))
    return OUTPUT_FAILED;
  if (!formatted(out,"  unsupported events: %llu\r\n", (unsigned long long)r->info.unsupported_events))
    return OUTPUT_FAILED;
  if (!formatted(out,"  unmatched events: %llu\r\n", (unsigned long long)r->info.unmatched_events))
    return OUTPUT_FAILED;
  if (!formatted(out,"  duplicate events: %llu\r\n", (unsigned long long)r->info.duplicate_events))
    return OUTPUT_FAILED;
  if (!formatted(out,"  port queue depth: %llu\r\n", (unsigned long long)r->info.port_queue_depth))
    return OUTPUT_FAILED;
  if (!formatted(out,"  port queue peak: %llu\r\n", (unsigned long long)r->info.port_queue_peak))
    return OUTPUT_FAILED;
  if (!formatted(out,"  port queue overflows: %llu\r\n", (unsigned long long)r->info.port_queue_overflows))
    return OUTPUT_FAILED;
  if (!formatted(out,"  service calls: %llu\r\n", (unsigned long long)r->info.service_calls))
    return OUTPUT_FAILED;
  if (!formatted(out,"  service events: %llu\r\n", (unsigned long long)r->info.service_events))
    return OUTPUT_FAILED;
  if (!formatted(out,"  sync in services: %llu\r\n", (unsigned long long)r->info.sync_in_services))
    return OUTPUT_FAILED;
  if (!formatted(out,"  service failures: %llu\r\n", (unsigned long long)r->info.service_failures))
    return OUTPUT_FAILED;
  if (!formatted(out,"  processed: %llu\r\n", (unsigned long long)r->info.processed))
    return OUTPUT_FAILED;
  if (!formatted(out,"  failures: %llu\r\n", (unsigned long long)r->info.failures))
    return OUTPUT_FAILED;
  if (!formatted(out,"  root fault: %s\r\n", r->info.root_fault?"Yes":"No"))
    return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_usb_event_raw(console_command_output_t out,
    const orgos_usb_event_raw_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"USB event raw (retained):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  last status: %llu\r\n", (unsigned long long)r->info.last_status))
    return OUTPUT_FAILED;
  if (!formatted(out,"  last control: %llu\r\n", (unsigned long long)r->info.last_control))
    return OUTPUT_FAILED;
  if (!formatted(out,"  unhandled parameter: 0x%016llx\r\n", (unsigned long long)r->info.unhandled_parameter))
    return OUTPUT_FAILED;
  if (!formatted(out,"  unhandled status: %llu\r\n", (unsigned long long)r->info.unhandled_status))
    return OUTPUT_FAILED;
  if (!formatted(out,"  unhandled control: %llu\r\n", (unsigned long long)r->info.unhandled_control))
    return OUTPUT_FAILED;
  if (!formatted(out,"  last portsc: 0x%016llx\r\n", (unsigned long long)r->info.last_portsc))
    return OUTPUT_FAILED;
  if (!formatted(out,"  last completion: %llu\r\n", (unsigned long long)r->info.last_completion))
    return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_usb_protocol(console_command_output_t out,
    const orgos_usb_protocol_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"USB protocol (live):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  index: %llu\r\n", (unsigned long long)r->info.index))
    return OUTPUT_FAILED;
  if (!formatted(out,"  major: %llu\r\n", (unsigned long long)r->info.major))
    return OUTPUT_FAILED;
  if (!formatted(out,"  minor: %llu\r\n", (unsigned long long)r->info.minor))
    return OUTPUT_FAILED;
  if (!formatted(out,"  name: %llu\r\n", (unsigned long long)r->info.name))
    return OUTPUT_FAILED;
  if (!formatted(out,"  first port: %llu\r\n", (unsigned long long)r->info.first_port))
    return OUTPUT_FAILED;
  if (!formatted(out,"  port count: %llu\r\n", (unsigned long long)r->info.port_count))
    return OUTPUT_FAILED;
  if (!formatted(out,"  slot type: %llu\r\n", (unsigned long long)r->info.slot_type))
    return OUTPUT_FAILED;
  if (!formatted(out,"  speed ids: %llu\r\n", (unsigned long long)r->info.speed_ids))
    return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_usb_root_port(console_command_output_t out,
    const orgos_usb_root_port_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"USB root port (live):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  index: %llu\r\n", (unsigned long long)r->info.index))
    return OUTPUT_FAILED;
  if (!formatted(out,"  port: %llu\r\n", (unsigned long long)r->info.port))
    return OUTPUT_FAILED;
  if (!formatted(out,"  speed: %llu\r\n", (unsigned long long)r->info.speed))
    return OUTPUT_FAILED;
  if (!formatted(out,"  link: %llu\r\n", (unsigned long long)r->info.link))
    return OUTPUT_FAILED;
  if (!formatted(out,"  connected: %s\r\n", r->info.connected?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  enabled: %s\r\n", r->info.enabled?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  overcurrent: %s\r\n", r->info.overcurrent?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  resetting: %s\r\n", r->info.resetting?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  powered: %s\r\n", r->info.powered?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  connect change: %s\r\n", r->info.connect_change?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  enable change: %s\r\n", r->info.enable_change?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  warm reset change: %s\r\n", r->info.warm_reset_change?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  overcurrent change: %s\r\n", r->info.overcurrent_change?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  reset change: %s\r\n", r->info.reset_change?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  link change: %s\r\n", r->info.link_change?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  config error change: %s\r\n", r->info.config_error_change?"Yes":"No"))
    return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_usb_root_port_raw(console_command_output_t out,
    const orgos_usb_root_port_raw_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"USB root port raw (live):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  index: %llu\r\n", (unsigned long long)r->info.index))
    return OUTPUT_FAILED;
  if (!formatted(out,"  port: %llu\r\n", (unsigned long long)r->info.port))
    return OUTPUT_FAILED;
  if (!formatted(out,"  portsc: 0x%016llx\r\n", (unsigned long long)r->info.portsc))
    return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_usb_device(console_command_output_t out,
    const orgos_usb_device_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"USB device (live):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  index: %llu\r\n", (unsigned long long)r->info.index))
    return OUTPUT_FAILED;
  if (!formatted(out,"  incarnation: %llu\r\n", (unsigned long long)r->info.incarnation))
    return OUTPUT_FAILED;
  if (!formatted(out,"  generation: %llu\r\n", (unsigned long long)r->info.generation))
    return OUTPUT_FAILED;
  if (!formatted(out,"  root port: %llu\r\n", (unsigned long long)r->info.root_port))
    return OUTPUT_FAILED;
  if (!formatted(out,"  parent slot: %llu\r\n", (unsigned long long)r->info.parent_slot))
    return OUTPUT_FAILED;
  if (!formatted(out,"  parent port: %llu\r\n", (unsigned long long)r->info.parent_port))
    return OUTPUT_FAILED;
  if (!formatted(out,"  slot: %llu\r\n", (unsigned long long)r->info.slot))
    return OUTPUT_FAILED;
  if (!formatted(out,"  address: %llu\r\n", (unsigned long long)r->info.address))
    return OUTPUT_FAILED;
  if (!formatted(out,"  vendor: %llu\r\n", (unsigned long long)r->info.vendor))
    return OUTPUT_FAILED;
  if (!formatted(out,"  product: %llu\r\n", (unsigned long long)r->info.product))
    return OUTPUT_FAILED;
  if (!formatted(out,"  speed: %llu\r\n", (unsigned long long)r->info.speed))
    return OUTPUT_FAILED;
  if (!formatted(out,"  state: %s\r\n", device_state(r->info.state)))
    return OUTPUT_FAILED;
  if (!formatted(out,"  attempted: %s\r\n", r->info.attempted?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  enumerated: %s\r\n", r->info.enumerated?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!r->info.generation && !text(out,"  Generation not assigned; record is not a successful device.\r\n"))return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_usb_enumeration(console_command_output_t out,
    const orgos_usb_enumeration_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"USB enumeration (retained):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  index: %llu\r\n", (unsigned long long)r->info.index))
    return OUTPUT_FAILED;
  if (!formatted(out,"  incarnation: %llu\r\n", (unsigned long long)r->info.incarnation))
    return OUTPUT_FAILED;
  if (!formatted(out,"  generation: %llu\r\n", (unsigned long long)r->info.generation))
    return OUTPUT_FAILED;
  if (!formatted(out,"  result: %llu\r\n", (unsigned long long)r->info.result))
    return OUTPUT_FAILED;
  if (!formatted(out,"  detail: %llu\r\n", (unsigned long long)r->info.detail))
    return OUTPUT_FAILED;
  if (!formatted(out,"  hub ports: %llu\r\n", (unsigned long long)r->info.hub_ports))
    return OUTPUT_FAILED;
  if (!formatted(out,"  hub port: %llu\r\n", (unsigned long long)r->info.hub_port))
    return OUTPUT_FAILED;
  if (!formatted(out,"  speed: %llu\r\n", (unsigned long long)r->info.speed))
    return OUTPUT_FAILED;
  if (!formatted(out,"  slot: %llu\r\n", (unsigned long long)r->info.slot))
    return OUTPUT_FAILED;
  if (!formatted(out,"  address: %llu\r\n", (unsigned long long)r->info.address))
    return OUTPUT_FAILED;
  if (!formatted(out,"  vendor: %llu\r\n", (unsigned long long)r->info.vendor))
    return OUTPUT_FAILED;
  if (!formatted(out,"  product: %llu\r\n", (unsigned long long)r->info.product))
    return OUTPUT_FAILED;
  if (!formatted(out,"  quirks: %llu\r\n", (unsigned long long)r->info.quirks))
    return OUTPUT_FAILED;
  if (!formatted(out,"  config length: %llu\r\n", (unsigned long long)r->info.config_length))
    return OUTPUT_FAILED;
  if (!formatted(out,"  stage: %llu\r\n", (unsigned long long)r->info.stage))
    return OUTPUT_FAILED;
  if (!formatted(out,"  slot attempted: %s\r\n", r->info.slot_attempted?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  slot confirmed: %s\r\n", r->info.slot_confirmed?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  prepare attempted: %s\r\n", r->info.prepare_attempted?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  address attempted: %s\r\n", r->info.address_attempted?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  bulk attempted: %s\r\n", r->info.bulk_attempted?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  ep0 failed: %s\r\n", r->info.ep0_failed?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  ep0 result: %llu\r\n", (unsigned long long)r->info.ep0_result))
    return OUTPUT_FAILED;
  if (!formatted(out,"  Enumeration: %s\r\n", r->info.result?"FAILED (retained attempt)":"successful"))return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_usb_enumeration_midi(console_command_output_t out,
    const orgos_usb_enumeration_midi_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"USB enumeration midi (retained):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  index: %llu\r\n", (unsigned long long)r->info.index))
    return OUTPUT_FAILED;
  if (!formatted(out,"  incarnation: %llu\r\n", (unsigned long long)r->info.incarnation))
    return OUTPUT_FAILED;
  if (!formatted(out,"  generation: %llu\r\n", (unsigned long long)r->info.generation))
    return OUTPUT_FAILED;
  if (!formatted(out,"  configuration: %llu\r\n", (unsigned long long)r->info.configuration))
    return OUTPUT_FAILED;
  if (!formatted(out,"  interface: %llu\r\n", (unsigned long long)r->info.interface))
    return OUTPUT_FAILED;
  if (!formatted(out,"  alternate: %llu\r\n", (unsigned long long)r->info.alternate))
    return OUTPUT_FAILED;
  if (!formatted(out,"  bulk in: %llu\r\n", (unsigned long long)r->info.bulk_in))
    return OUTPUT_FAILED;
  if (!formatted(out,"  bulk out: %llu\r\n", (unsigned long long)r->info.bulk_out))
    return OUTPUT_FAILED;
  if (!formatted(out,"  in cables: %llu\r\n", (unsigned long long)r->info.in_cables))
    return OUTPUT_FAILED;
  if (!formatted(out,"  out cables: %llu\r\n", (unsigned long long)r->info.out_cables))
    return OUTPUT_FAILED;
  if (!formatted(out,"  in mps: %llu\r\n", (unsigned long long)r->info.in_mps))
    return OUTPUT_FAILED;
  if (!formatted(out,"  out mps: %llu\r\n", (unsigned long long)r->info.out_mps))
    return OUTPUT_FAILED;
  if (!formatted(out,"  midi found: %s\r\n", r->info.midi_found?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  in found: %s\r\n", r->info.in_found?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  out found: %s\r\n", r->info.out_found?"Yes":"No"))
    return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_usb_hub_notification(console_command_output_t out,
    const orgos_usb_hub_notification_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"USB hub notification (retained):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  state: %llu\r\n", (unsigned long long)r->info.state))
    return OUTPUT_FAILED;
  if (!formatted(out,"  slot: %llu\r\n", (unsigned long long)r->info.slot))
    return OUTPUT_FAILED;
  if (!formatted(out,"  endpoint: %llu\r\n", (unsigned long long)r->info.endpoint))
    return OUTPUT_FAILED;
  if (!formatted(out,"  completion: %llu\r\n", (unsigned long long)r->info.completion))
    return OUTPUT_FAILED;
  if (!formatted(out,"  length: %llu\r\n", (unsigned long long)r->info.length))
    return OUTPUT_FAILED;
  if (!formatted(out,"  changes: %llu\r\n", (unsigned long long)r->info.changes))
    return OUTPUT_FAILED;
  if (!formatted(out,"  transfer trb: 0x%016llx\r\n", (unsigned long long)r->info.transfer_trb))
    return OUTPUT_FAILED;
  if (!formatted(out,"  notifications: %llu\r\n", (unsigned long long)r->info.notifications))
    return OUTPUT_FAILED;
  if (!formatted(out,"  ring wraps: %llu\r\n", (unsigned long long)r->info.ring_wraps))
    return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_usb_hub_cached(console_command_output_t out,
    const orgos_usb_hub_cached_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"USB hub cached (cached):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  index: %llu\r\n", (unsigned long long)r->info.index))
    return OUTPUT_FAILED;
  if (!formatted(out,"  port: %llu\r\n", (unsigned long long)r->info.port))
    return OUTPUT_FAILED;
  if (!formatted(out,"  sequence: %llu\r\n", (unsigned long long)r->info.sequence))
    return OUTPUT_FAILED;
  if (!formatted(out,"  observed us: %llu\r\n", (unsigned long long)r->info.observed_us))
    return OUTPUT_FAILED;
  if (!formatted(out,"  epoch: %llu\r\n", (unsigned long long)r->info.epoch))
    return OUTPUT_FAILED;
  if (!formatted(out,"  status: %llu\r\n", (unsigned long long)r->info.status))
    return OUTPUT_FAILED;
  if (!formatted(out,"  change: %llu\r\n", (unsigned long long)r->info.change))
    return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_usb_history(console_command_output_t out,
    const orgos_usb_history_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"USB history (retained):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  oldest: %llu\r\n", (unsigned long long)r->info.oldest))
    return OUTPUT_FAILED;
  if (!formatted(out,"  latest: %llu\r\n", (unsigned long long)r->info.latest))
    return OUTPUT_FAILED;
  if (!formatted(out,"  retained: %llu\r\n", (unsigned long long)r->info.retained))
    return OUTPUT_FAILED;
  if (!formatted(out,"  displaced: %llu\r\n", (unsigned long long)r->info.displaced))
    return OUTPUT_FAILED;
  if (!formatted(out,"  exhausted: %s\r\n", r->info.exhausted?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  recorded: %llu\r\n", (unsigned long long)r->info.recorded))
    return OUTPUT_FAILED;
  if (!formatted(out,"  consumed: %llu\r\n", (unsigned long long)r->info.consumed))
    return OUTPUT_FAILED;
  if (!formatted(out,"  dropped: %llu\r\n", (unsigned long long)r->info.dropped))
    return OUTPUT_FAILED;
  if (!formatted(out,"  acknowledgements: %llu\r\n", (unsigned long long)r->info.acknowledgements))
    return OUTPUT_FAILED;
  if (!formatted(out,"  errors: %llu\r\n", (unsigned long long)r->info.errors))
    return OUTPUT_FAILED;
  if (!formatted(out,"  queued: %llu\r\n", (unsigned long long)r->info.queued))
    return OUTPUT_FAILED;
  if (!formatted(out,"  last error port: %llu\r\n", (unsigned long long)r->info.last_error_port))
    return OUTPUT_FAILED;
  if (!formatted(out,"  failed: %s\r\n", r->info.failed?"Yes":"No"))
    return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_usb_history_record(console_command_output_t out,
    const orgos_usb_history_record_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"USB history record (retained):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  sequence: %llu\r\n", (unsigned long long)r->info.sequence))
    return OUTPUT_FAILED;
  if (!formatted(out,"  observed us: %llu\r\n", (unsigned long long)r->info.observed_us))
    return OUTPUT_FAILED;
  if (!formatted(out,"  epoch: %llu\r\n", (unsigned long long)r->info.epoch))
    return OUTPUT_FAILED;
  if (!formatted(out,"  port: %llu\r\n", (unsigned long long)r->info.port))
    return OUTPUT_FAILED;
  if (!formatted(out,"  status: %llu\r\n", (unsigned long long)r->info.status))
    return OUTPUT_FAILED;
  if (!formatted(out,"  change: %llu\r\n", (unsigned long long)r->info.change))
    return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_usb_resources(console_command_output_t out,
    const orgos_usb_resources_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"USB resources (live):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  downstream capacity: %llu\r\n", (unsigned long long)r->info.downstream_capacity))
    return OUTPUT_FAILED;
  if (!formatted(out,"  downstream free: %llu\r\n", (unsigned long long)r->info.downstream_free))
    return OUTPUT_FAILED;
  if (!formatted(out,"  downstream owned: %llu\r\n", (unsigned long long)r->info.downstream_owned))
    return OUTPUT_FAILED;
  if (!formatted(out,"  assigned slots: %llu\r\n", (unsigned long long)r->info.assigned_slots))
    return OUTPUT_FAILED;
  if (!formatted(out,"  pending slots: %llu\r\n", (unsigned long long)r->info.pending_slots))
    return OUTPUT_FAILED;
  if (!formatted(out,"  controller pages: %llu\r\n", (unsigned long long)r->info.controller_pages))
    return OUTPUT_FAILED;
  if (!formatted(out,"  hub pages: %llu\r\n", (unsigned long long)r->info.hub_pages))
    return OUTPUT_FAILED;
  if (!formatted(out,"  downstream pages: %llu\r\n", (unsigned long long)r->info.downstream_pages))
    return OUTPUT_FAILED;
  if (!formatted(out,"  waiter capacity: %llu\r\n", (unsigned long long)r->info.waiter_capacity))
    return OUTPUT_FAILED;
  if (!formatted(out,"  active waiters: %llu\r\n", (unsigned long long)r->info.active_waiters))
    return OUTPUT_FAILED;
  if (!formatted(out,"  completed waiters: %llu\r\n", (unsigned long long)r->info.completed_waiters))
    return OUTPUT_FAILED;
  if (!formatted(out,"  controller running: %s\r\n", r->info.controller_running?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  command outstanding: %s\r\n", r->info.command_outstanding?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  command ring failed: %s\r\n", r->info.command_ring_failed?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  dispatch failed: %s\r\n", r->info.dispatch_failed?"Yes":"No"))
    return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_usb_resource_detail(console_command_output_t out,
    const orgos_usb_resource_detail_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"USB resource detail (live):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  command waiters: %llu\r\n", (unsigned long long)r->info.command_waiters))
    return OUTPUT_FAILED;
  if (!formatted(out,"  hub waiters: %llu\r\n", (unsigned long long)r->info.hub_waiters))
    return OUTPUT_FAILED;
  if (!formatted(out,"  downstream waiters: %llu\r\n", (unsigned long long)r->info.downstream_waiters))
    return OUTPUT_FAILED;
  if (!formatted(out,"  orphan waiters: %llu\r\n", (unsigned long long)r->info.orphan_waiters))
    return OUTPUT_FAILED;
  if (!formatted(out,"  waiter high water: %llu\r\n", (unsigned long long)r->info.waiter_high_water))
    return OUTPUT_FAILED;
  if (!formatted(out,"  command reserve: %llu\r\n", (unsigned long long)r->info.command_reserve))
    return OUTPUT_FAILED;
  if (!formatted(out,"  capacity rejections: %llu\r\n", (unsigned long long)r->info.capacity_rejections))
    return OUTPUT_FAILED;
  if (!formatted(out,"  duplicate rejections: %llu\r\n", (unsigned long long)r->info.duplicate_rejections))
    return OUTPUT_FAILED;
  if (!formatted(out,"  invalid rejections: %llu\r\n", (unsigned long long)r->info.invalid_rejections))
    return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_usb_transfers(console_command_output_t out,
    const orgos_usb_transfers_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"USB transfers (live):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  generation: %llu\r\n", (unsigned long long)r->info.generation))
    return OUTPUT_FAILED;
  if (!formatted(out,"  slot: %llu\r\n", (unsigned long long)r->info.slot))
    return OUTPUT_FAILED;
  if (!formatted(out,"  active waiters: %llu\r\n", (unsigned long long)r->info.active_waiters))
    return OUTPUT_FAILED;
  if (!formatted(out,"  quiesced: %s\r\n", r->info.quiesced?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  ep0 active: %s\r\n", r->info.ep0_active?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  ep0 failed: %s\r\n", r->info.ep0_failed?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  ep0 submitted: %s\r\n", r->info.ep0_submitted?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  ep0 complete: %s\r\n", r->info.ep0_complete?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  ep0 code: %llu\r\n", (unsigned long long)r->info.ep0_code))
    return OUTPUT_FAILED;
  if (!formatted(out,"  ep0 uncertain: %s\r\n", r->info.ep0_uncertain?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  ep0 late: %llu\r\n", (unsigned long long)r->info.ep0_late))
    return OUTPUT_FAILED;
  if (!formatted(out,"  ep0 state valid: %s\r\n", r->info.ep0_state_valid?"Yes":"No"))
    return OUTPUT_FAILED;
  if (r->info.ep0_state_valid && !formatted(out,"  ep0 state: %llu\r\n", (unsigned long long)r->info.ep0_state))
    return OUTPUT_FAILED;
  if (!formatted(out,"  out active: %s\r\n", r->info.out_active?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  out waiter pending: %s\r\n", r->info.out_waiter_pending?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  in started: %s\r\n", r->info.in_started?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  in pending: %s\r\n", r->info.in_pending?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  in completed: %s\r\n", r->info.in_completed?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  in failed: %s\r\n", r->info.in_failed?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  in code: %llu\r\n", (unsigned long long)r->info.in_code))
    return OUTPUT_FAILED;
  if (!formatted(out,"  endpoint states valid: %s\r\n", r->info.endpoint_states_valid?"Yes":"No"))
    return OUTPUT_FAILED;
  if (r->info.endpoint_states_valid && !formatted(out,"  in state: %llu\r\n", (unsigned long long)r->info.in_state))
    return OUTPUT_FAILED;
  if (r->info.endpoint_states_valid && !formatted(out,"  out state: %llu\r\n", (unsigned long long)r->info.out_state))
    return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_usb_midi_in_transport(console_command_output_t out,
    const orgos_usb_midi_in_transport_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"USB midi in transport (live):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  generation: %llu\r\n", (unsigned long long)r->info.generation))
    return OUTPUT_FAILED;
  if (!formatted(out,"  slot: %llu\r\n", (unsigned long long)r->info.slot))
    return OUTPUT_FAILED;
  if (!formatted(out,"  started: %s\r\n", r->info.started?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  failed: %s\r\n", r->info.failed?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  paused: %s\r\n", r->info.paused?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  queue depth: %llu\r\n", (unsigned long long)r->info.queue_depth))
    return OUTPUT_FAILED;
  if (!formatted(out,"  queue peak: %llu\r\n", (unsigned long long)r->info.queue_peak))
    return OUTPUT_FAILED;
  if (!formatted(out,"  pauses: %llu\r\n", (unsigned long long)r->info.pauses))
    return OUTPUT_FAILED;
  if (!formatted(out,"  ring wraps: %llu\r\n", (unsigned long long)r->info.ring_wraps))
    return OUTPUT_FAILED;
  if (!formatted(out,"  transfers: %llu\r\n", (unsigned long long)r->info.transfers))
    return OUTPUT_FAILED;
  if (!formatted(out,"  bytes: %llu\r\n", (unsigned long long)r->info.bytes))
    return OUTPUT_FAILED;
  if (!formatted(out,"  last completion: %llu\r\n", (unsigned long long)r->info.last_completion))
    return OUTPUT_FAILED;
  if (!formatted(out,"  last arm result: %llu\r\n", (unsigned long long)r->info.last_arm_result))
    return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_usb_auto_ports(console_command_output_t out,
    const orgos_usb_auto_ports_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"USB auto ports (cached):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  pending: %s\r\n", r->info.pending?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  next port: %llu\r\n", (unsigned long long)r->info.next_port))
    return OUTPUT_FAILED;
  if (!formatted(out,"  cached valid: %s\r\n", r->info.cached_valid?"Yes":"No"))
    return OUTPUT_FAILED;
  if (r->info.cached_valid && !formatted(out,"  observed us: %llu\r\n", (unsigned long long)r->info.observed_us))
    return OUTPUT_FAILED;
  if (r->info.cached_valid && !formatted(out,"  observed pending: %llu\r\n", (unsigned long long)r->info.observed_pending))
    return OUTPUT_FAILED;
  if (r->info.cached_valid && !formatted(out,"  observed next: %llu\r\n", (unsigned long long)r->info.observed_next))
    return OUTPUT_FAILED;
  if (r->info.cached_valid && !formatted(out,"  eligible: %llu\r\n", (unsigned long long)r->info.eligible))
    return OUTPUT_FAILED;
  if (r->info.cached_valid && !formatted(out,"  record ready: %llu\r\n", (unsigned long long)r->info.record_ready))
    return OUTPUT_FAILED;
  if (r->info.cached_valid && !formatted(out,"  selected: %llu\r\n", (unsigned long long)r->info.selected))
    return OUTPUT_FAILED;
  if (r->info.cached_valid && !formatted(out,"  free contexts: %llu\r\n", (unsigned long long)r->info.free_contexts))
    return OUTPUT_FAILED;
  if (r->info.cached_valid && !formatted(out,"  waiter headroom: %llu\r\n", (unsigned long long)r->info.waiter_headroom))
    return OUTPUT_FAILED;
  if (r->info.cached_valid && !formatted(out,"  resources ready: %s\r\n", r->info.resources_ready?"Yes":"No"))
    return OUTPUT_FAILED;
  if (r->info.cached_valid && !formatted(out,"  would admit: %s\r\n", r->info.would_admit?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!r->info.cached_valid && !text(out,"  No owner admission observation cached.\r\n"))return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_usb_auto_port(console_command_output_t out,
    const orgos_usb_auto_port_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"USB auto port (cached):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  index: %llu\r\n", (unsigned long long)r->info.index))
    return OUTPUT_FAILED;
  if (!formatted(out,"  port: %llu\r\n", (unsigned long long)r->info.port))
    return OUTPUT_FAILED;
  if (!formatted(out,"  pending: %s\r\n", r->info.pending?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  epoch: %llu\r\n", (unsigned long long)r->info.epoch))
    return OUTPUT_FAILED;
  if (!formatted(out,"  cached valid: %s\r\n", r->info.cached_valid?"Yes":"No"))
    return OUTPUT_FAILED;
  if (r->info.cached_valid && !formatted(out,"  observed epoch: %llu\r\n", (unsigned long long)r->info.observed_epoch))
    return OUTPUT_FAILED;
  if (r->info.cached_valid && !formatted(out,"  observed us: %llu\r\n", (unsigned long long)r->info.observed_us))
    return OUTPUT_FAILED;
  if (r->info.cached_valid && !formatted(out,"  result: %llu\r\n", (unsigned long long)r->info.result))
    return OUTPUT_FAILED;
  if (r->info.cached_valid && !formatted(out,"  status: %llu\r\n", (unsigned long long)r->info.status))
    return OUTPUT_FAILED;
  if (r->info.cached_valid && !formatted(out,"  change: %llu\r\n", (unsigned long long)r->info.change))
    return OUTPUT_FAILED;
  if (r->info.cached_valid && !formatted(out,"  generation: %llu\r\n", (unsigned long long)r->info.generation))
    return OUTPUT_FAILED;
  if (r->info.cached_valid && !formatted(out,"  slot: %llu\r\n", (unsigned long long)r->info.slot))
    return OUTPUT_FAILED;
  if (!r->info.cached_valid && !text(out,"  No owner admission observation cached.\r\n"))return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_usb_recovery(console_command_output_t out,
    const orgos_usb_recovery_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"USB recovery (live):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  generation: %llu\r\n", (unsigned long long)r->info.generation))
    return OUTPUT_FAILED;
  if (!formatted(out,"  result: %llu\r\n", (unsigned long long)r->info.result))
    return OUTPUT_FAILED;
  if (!formatted(out,"  slot: %llu\r\n", (unsigned long long)r->info.slot))
    return OUTPUT_FAILED;
  if (!formatted(out,"  ep0 submitted: %s\r\n", r->info.ep0_submitted?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  ep0 complete: %s\r\n", r->info.ep0_complete?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  ep0 code: %llu\r\n", (unsigned long long)r->info.ep0_code))
    return OUTPUT_FAILED;
  if (!formatted(out,"  ep0 state valid: %s\r\n", r->info.ep0_state_valid?"Yes":"No"))
    return OUTPUT_FAILED;
  if (r->info.ep0_state_valid && !formatted(out,"  ep0 state: %llu\r\n", (unsigned long long)r->info.ep0_state))
    return OUTPUT_FAILED;
  if (!formatted(out,"  ep0 late: %llu\r\n", (unsigned long long)r->info.ep0_late))
    return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_usb_lifecycle(console_command_output_t out,
    const orgos_usb_lifecycle_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"USB lifecycle (retained):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  generation: %llu\r\n", (unsigned long long)r->info.generation))
    return OUTPUT_FAILED;
  if (!formatted(out,"  next: %llu\r\n", (unsigned long long)r->info.next))
    return OUTPUT_FAILED;
  if (!formatted(out,"  slot: %llu\r\n", (unsigned long long)r->info.slot))
    return OUTPUT_FAILED;
  if (!formatted(out,"  waiters: %llu\r\n", (unsigned long long)r->info.waiters))
    return OUTPUT_FAILED;
  if (!formatted(out,"  quiesced: %s\r\n", r->info.quiesced?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  disabled: %s\r\n", r->info.disabled?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  cleaned: %s\r\n", r->info.cleaned?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  in started: %s\r\n", r->info.in_started?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  in pending: %s\r\n", r->info.in_pending?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  in completed: %s\r\n", r->info.in_completed?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  executor valid: %s\r\n", r->info.executor_valid?"Yes":"No"))
    return OUTPUT_FAILED;
  if (r->info.executor_valid && !formatted(out,"  executor state: %llu\r\n", (unsigned long long)r->info.executor_state))
    return OUTPUT_FAILED;
  if (r->info.executor_valid && !formatted(out,"  last action: %llu\r\n", (unsigned long long)r->info.last_action))
    return OUTPUT_FAILED;
  if (r->info.executor_valid && !formatted(out,"  steps: %llu\r\n", (unsigned long long)r->info.steps))
    return OUTPUT_FAILED;
  if (r->info.executor_valid && !formatted(out,"  last result: %llu\r\n", (unsigned long long)r->info.last_result))
    return OUTPUT_FAILED;
  if (r->info.executor_valid && !formatted(out,"  succeeded: %s\r\n", r->info.succeeded?"Yes":"No"))
    return OUTPUT_FAILED;
  if (r->info.executor_valid && !formatted(out,"  fault: %llu\r\n", (unsigned long long)r->info.fault))
    return OUTPUT_FAILED;
  if (r->info.executor_valid && !formatted(out,"  executor slot: %llu\r\n", (unsigned long long)r->info.executor_slot))
    return OUTPUT_FAILED;
  if (r->info.executor_valid && !formatted(out,"  command result: %llu\r\n", (unsigned long long)r->info.command_result))
    return OUTPUT_FAILED;
  if (r->info.executor_valid && !formatted(out,"  completion: %llu\r\n", (unsigned long long)r->info.completion))
    return OUTPUT_FAILED;
  if (r->info.executor_valid && !formatted(out,"  observed generation: %llu\r\n", (unsigned long long)r->info.observed_generation))
    return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_midi_receiver(console_command_output_t out,
    const orgos_midi_receiver_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"MIDI receiver (live):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  generation: %llu\r\n", (unsigned long long)r->info.generation))
    return OUTPUT_FAILED;
  if (!formatted(out,"  state: %llu\r\n", (unsigned long long)r->info.state))
    return OUTPUT_FAILED;
  if (!formatted(out,"  slot: %llu\r\n", (unsigned long long)r->info.slot))
    return OUTPUT_FAILED;
  if (!formatted(out,"  cables: %llu\r\n", (unsigned long long)r->info.cables))
    return OUTPUT_FAILED;
  if (!formatted(out,"  transfers: %llu\r\n", (unsigned long long)r->info.transfers))
    return OUTPUT_FAILED;
  if (!formatted(out,"  events: %llu\r\n", (unsigned long long)r->info.events))
    return OUTPUT_FAILED;
  if (!formatted(out,"  rejected: %llu\r\n", (unsigned long long)r->info.rejected))
    return OUTPUT_FAILED;
  if (!formatted(out,"  staged: %llu\r\n", (unsigned long long)r->info.staged))
    return OUTPUT_FAILED;
  if (!formatted(out,"  queue depth: %llu\r\n", (unsigned long long)r->info.queue_depth))
    return OUTPUT_FAILED;
  if (!formatted(out,"  queue peak: %llu\r\n", (unsigned long long)r->info.queue_peak))
    return OUTPUT_FAILED;
  if (!formatted(out,"  discard unclaimed: %s\r\n", r->info.discard_unclaimed?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  unclaimed dropped: %llu\r\n", (unsigned long long)r->info.unclaimed_dropped))
    return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_midi_input(console_command_output_t out,
    const orgos_midi_input_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"MIDI input (live):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  generation: %llu\r\n", (unsigned long long)r->info.generation))
    return OUTPUT_FAILED;
  if (!formatted(out,"  cables: %llu\r\n", (unsigned long long)r->info.cables))
    return OUTPUT_FAILED;
  if (!formatted(out,"  attached: %s\r\n", r->info.attached?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  lost: %s\r\n", r->info.lost?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  port filtered: %s\r\n", r->info.port_filtered?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  open cables: %llu\r\n", (unsigned long long)r->info.open_cables))
    return OUTPUT_FAILED;
  if (!formatted(out,"  unclaimed packets: %llu\r\n", (unsigned long long)r->info.unclaimed_packets))
    return OUTPUT_FAILED;
  if (!formatted(out,"  closed events: %llu\r\n", (unsigned long long)r->info.closed_events))
    return OUTPUT_FAILED;
  if (!formatted(out,"  packets: %llu\r\n", (unsigned long long)r->info.packets))
    return OUTPUT_FAILED;
  if (!formatted(out,"  malformed: %llu\r\n", (unsigned long long)r->info.malformed))
    return OUTPUT_FAILED;
  if (!formatted(out,"  short messages: %llu\r\n", (unsigned long long)r->info.short_messages))
    return OUTPUT_FAILED;
  if (!formatted(out,"  sysex begins: %llu\r\n", (unsigned long long)r->info.sysex_begins))
    return OUTPUT_FAILED;
  if (!formatted(out,"  sysex bytes: %llu\r\n", (unsigned long long)r->info.sysex_bytes))
    return OUTPUT_FAILED;
  if (!formatted(out,"  sysex ends: %llu\r\n", (unsigned long long)r->info.sysex_ends))
    return OUTPUT_FAILED;
  if (!formatted(out,"  sysex aborts: %llu\r\n", (unsigned long long)r->info.sysex_aborts))
    return OUTPUT_FAILED;
  if (!formatted(out,"  fifo losses: %llu\r\n", (unsigned long long)r->info.fifo_losses))
    return OUTPUT_FAILED;
  if (!formatted(out,"  queue depth: %llu\r\n", (unsigned long long)r->info.queue_depth))
    return OUTPUT_FAILED;
  if (!formatted(out,"  queue peak: %llu\r\n", (unsigned long long)r->info.queue_peak))
    return OUTPUT_FAILED;
  if (!formatted(out,"  pending aborts: %llu\r\n", (unsigned long long)r->info.pending_aborts))
    return OUTPUT_FAILED;
  if (!text(out,"  Counts only; MIDI payload and terminal ABORT are not consumed.\r\n"))return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_midi_input_cable(console_command_output_t out,
    const orgos_midi_input_cable_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"MIDI input cable (live):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  generation: %llu\r\n", (unsigned long long)r->info.generation))
    return OUTPUT_FAILED;
  if (!formatted(out,"  cable: %llu\r\n", (unsigned long long)r->info.cable))
    return OUTPUT_FAILED;
  if (!formatted(out,"  data lost: %s\r\n", r->info.data_lost?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  overflow packets: %llu\r\n", (unsigned long long)r->info.overflow_packets))
    return OUTPUT_FAILED;
  if (!formatted(out,"  dropped packets: %llu\r\n", (unsigned long long)r->info.dropped_packets))
    return OUTPUT_FAILED;
  if (!formatted(out,"  queue depth: %llu\r\n", (unsigned long long)r->info.queue_depth))
    return OUTPUT_FAILED;
  if (!formatted(out,"  queue peak: %llu\r\n", (unsigned long long)r->info.queue_peak))
    return OUTPUT_FAILED;
  if (!formatted(out,"  pending abort: %s\r\n", r->info.pending_abort?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  capacity: %llu\r\n", (unsigned long long)r->info.capacity))
    return OUTPUT_FAILED;
  if (!text(out,"  Counts only; MIDI payload and terminal ABORT are not consumed.\r\n"))return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_midi_output(console_command_output_t out,
    const orgos_midi_output_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"MIDI output (live):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  generation: %llu\r\n", (unsigned long long)r->info.generation))
    return OUTPUT_FAILED;
  if (!formatted(out,"  state: %s\r\n", output_state(r->info.state)))
    return OUTPUT_FAILED;
  if (!formatted(out,"  slot: %llu\r\n", (unsigned long long)r->info.slot))
    return OUTPUT_FAILED;
  if (!formatted(out,"  cables: %llu\r\n", (unsigned long long)r->info.cables))
    return OUTPUT_FAILED;
  if (!formatted(out,"  accepted: %llu\r\n", (unsigned long long)r->info.accepted))
    return OUTPUT_FAILED;
  if (!formatted(out,"  confirmed: %llu\r\n", (unsigned long long)r->info.confirmed))
    return OUTPUT_FAILED;
  if (!formatted(out,"  transfers: %llu\r\n", (unsigned long long)r->info.transfers))
    return OUTPUT_FAILED;
  if (!formatted(out,"  failures: %llu\r\n", (unsigned long long)r->info.failures))
    return OUTPUT_FAILED;
  if (!formatted(out,"  full rejections: %llu\r\n", (unsigned long long)r->info.full_rejections))
    return OUTPUT_FAILED;
  if (!formatted(out,"  queue depth: %llu\r\n", (unsigned long long)r->info.queue_depth))
    return OUTPUT_FAILED;
  if (!formatted(out,"  queue peak: %llu\r\n", (unsigned long long)r->info.queue_peak))
    return OUTPUT_FAILED;
  if (!formatted(out,"  in flight: %llu\r\n", (unsigned long long)r->info.in_flight))
    return OUTPUT_FAILED;
  if (!formatted(out,"  last error: %llu\r\n", (unsigned long long)r->info.last_error))
    return OUTPUT_FAILED;
  if (!formatted(out,"  sysex active: %s\r\n", r->info.sysex_active?"Yes":"No"))
    return OUTPUT_FAILED;
  if (!formatted(out,"  sysex cable: %llu\r\n", (unsigned long long)r->info.sysex_cable))
    return OUTPUT_FAILED;
  if (!formatted(out,"  sysex staged: %llu\r\n", (unsigned long long)r->info.sysex_staged))
    return OUTPUT_FAILED;
  if (!formatted(out,"  sysex started: %llu\r\n", (unsigned long long)r->info.sysex_started))
    return OUTPUT_FAILED;
  if (!formatted(out,"  sysex completed: %llu\r\n", (unsigned long long)r->info.sysex_completed))
    return OUTPUT_FAILED;
  if (!formatted(out,"  sysex payload bytes: %llu\r\n", (unsigned long long)r->info.sysex_payload_bytes))
    return OUTPUT_FAILED;
  if (!formatted(out,"  sysex fragments: %llu\r\n", (unsigned long long)r->info.sysex_fragments))
    return OUTPUT_FAILED;
  if (!formatted(out,"  sysex cancelled: %llu\r\n", (unsigned long long)r->info.sysex_cancelled))
    return OUTPUT_FAILED;
  if (!text(out,"  Local acceptance and USB confirmation do not prove external MIDI delivery.\r\n"))return OUTPUT_FAILED;
  return SHOWN;
}

static shown_t print_midi_output_losses(console_command_output_t out,
    const orgos_midi_output_losses_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  if (!text(out,"MIDI output losses (boot retained):\r\n"))return OUTPUT_FAILED;
  if (!formatted(out,"  not submitted: %llu\r\n", (unsigned long long)r->info.not_submitted))
    return OUTPUT_FAILED;
  if (!formatted(out,"  submitted unconfirmed: %llu\r\n", (unsigned long long)r->info.submitted_unconfirmed))
    return OUTPUT_FAILED;
  if (!formatted(out,"  loss events: %llu\r\n", (unsigned long long)r->info.loss_events))
    return OUTPUT_FAILED;
  if (!formatted(out,"  invariant violations: %llu\r\n", (unsigned long long)r->info.invariant_violations))
    return OUTPUT_FAILED;
  if (!formatted(out,"  last valid: %s\r\n", r->info.last_valid?"Yes":"No"))
    return OUTPUT_FAILED;
  if (r->info.last_valid && !formatted(out,"  last generation: %llu\r\n", (unsigned long long)r->info.last_generation))
    return OUTPUT_FAILED;
  if (r->info.last_valid && !formatted(out,"  last state: %llu\r\n", (unsigned long long)r->info.last_state))
    return OUTPUT_FAILED;
  if (r->info.last_valid && !formatted(out,"  last error: %llu\r\n", (unsigned long long)r->info.last_error))
    return OUTPUT_FAILED;
  if (r->info.last_valid && !formatted(out,"  last not submitted: %llu\r\n", (unsigned long long)r->info.last_not_submitted))
    return OUTPUT_FAILED;
  if (r->info.last_valid && !formatted(out,"  last submitted unconfirmed: %llu\r\n", (unsigned long long)r->info.last_submitted_unconfirmed))
    return OUTPUT_FAILED;
  if (!text(out,"  Local acceptance and USB confirmation do not prove external MIDI delivery.\r\n"))return OUTPUT_FAILED;
  return SHOWN;
}

#define SHOW(domain, name, ...) do { \
  orgos_##domain##_##name##_result_t r = orgos_##domain##_get_##name(__VA_ARGS__); \
  shown_t shown = print_##domain##_##name(out, &r); \
  if (shown != SHOWN)return finish(shown); \
} while (0)
static bool generation(const char *args, uint32_t *g) {
  return console_arg_u32(&args, g) && *g && console_arg_end(args);
}
static console_command_result_t enumeration(const char *args, console_command_output_t out) {
  uint32_t index;
  if (!console_arg_word(&args,"record") || !console_arg_u32(&args, &index) ||
      index >= 4 || !console_arg_end(args))return message(out,"Usage: usb enumstate record <0-3>\r\n");
  orgos_usb_device_result_t device = orgos_usb_get_device(index);
  if (device.call.status || device.result != OBS_PRESENT)
    return finish(unavailable(out, device.call, device.result));
  SHOW(usb, enumeration, index, device.info.incarnation);
  SHOW(usb, enumeration_midi, index, device.info.incarnation);
  if (device.info.generation)SHOW(usb, transfers, (uint32_t)device.info.generation);
  return COMMAND_CONTINUE;
}
console_command_result_t console_usb_observe(const char *args, console_command_output_t out) {
  bool handled;
  console_command_result_t hardware = console_usb_hardware(args, out, &handled);
  if (handled) return hardware;
  const char *original = args;
  if (console_arg_word(&args,"auto")) {
    if (console_arg_command(&args,"ports")) {
      SHOW(usb, auto_ports);
      for (uint32_t i = 0;i<4;i++)SHOW(usb, auto_port, i);
      return COMMAND_CONTINUE;
    }
    return console_usb_auto(original, out);
  }
  args = original;
  if (console_arg_command(&args,"state")) {
    SHOW(usb, controller);SHOW(usb, controller_raw);return COMMAND_CONTINUE;
  }
  if (console_arg_command(&args,"events")) {
    SHOW(usb, events);SHOW(usb, event_raw);return COMMAND_CONTINUE;
  }
  if (console_arg_word(&args,"topology")) {
    bool detail = console_arg_command(&args,"detail");
    if (!detail && !console_arg_end(args))return message(out,"Usage: usb topology [detail]\r\n");
    if (!text(out,"Logical root ports and protocol ranges; no physical socket pairing.\r\n"
        "Managed discovery covers the internal USB 2.0 hub. SuperSpeed topology is not implemented.\r\n"))return COMMAND_OUTPUT_ERROR;
    orgos_usb_controller_result_t cap = orgos_usb_get_controller();
    shown_t shown = print_usb_controller(out, &cap);if (shown != SHOWN)return finish(shown);
    bool covered[256] = {false};
    for (uint32_t i = 0;i <= 64;i++) {
      orgos_usb_protocol_result_t p = orgos_usb_get_protocol(i);
      if (!p.call.status && p.result == OBS_END)break;
      shown = print_usb_protocol(out, &p);if (shown != SHOWN)return finish(shown);
      uint64_t first = p.info.first_port, count = p.info.port_count;
      if (!first || !count || first + count - 1 > cap.info.max_ports) {
        if (!text(out, "  INVALID protocol root-port range.\r\n"))
          return COMMAND_OUTPUT_ERROR;
      } else {
        for (uint64_t port = first; port < first + count; port++) {
          if (covered[port] && !formatted(out,
              "  WARNING: root port %llu has overlapping protocol ranges.\r\n",
              (unsigned long long)port)) return COMMAND_OUTPUT_ERROR;
          covered[port] = true;
        }
      }
    }
    orgos_usb_hub_topology_result_t hub = orgos_usb_get_hub_topology();
    if (hub.call.status || hub.result != OBS_PRESENT) {
      shown = unavailable(out, hub.call, hub.result);
      if (shown == OUTPUT_FAILED) return COMMAND_OUTPUT_ERROR;
    } else if (!formatted(out, "Internal USB 2.0 hub (retained): root port %llu, "
        "slot %llu, USB address %llu, speed %llu, downstream ports %llu, "
        "service available %s\r\n", (unsigned long long)hub.info.root_port,
        (unsigned long long)hub.info.slot, (unsigned long long)hub.info.address,
        (unsigned long long)hub.info.speed,
        (unsigned long long)hub.info.downstream_ports,
        hub.info.available ? "Yes" : "No")) return COMMAND_OUTPUT_ERROR;
    for (uint32_t i = 0;i<cap.info.max_ports;i++) {
      if (!covered[i+1] && !formatted(out,
          "  WARNING: root port %u has no protocol mapping.\r\n", i+1))
        return COMMAND_OUTPUT_ERROR;
      SHOW(usb, root_port, i);
      if (detail)SHOW(usb, root_port_raw, i);
    }
    return COMMAND_CONTINUE;
  }
  if (console_arg_command(&args,"devices")) {
    for (uint32_t i = 0;i<4;i++) {
      orgos_usb_device_result_t d = orgos_usb_get_device(i);
      if (!d.call.status && d.result == OBS_ABSENT)continue;
      shown_t shown = print_usb_device(out, &d);if (shown != SHOWN)return finish(shown);
    }
    orgos_usb_device_result_t end = orgos_usb_get_device(4);
    if (end.call.status || end.result != OBS_END)
      return finish(unavailable(out, end.call, end.result));
    return COMMAND_CONTINUE;
  }
  if (console_arg_word(&args,"enumstate"))return enumeration(args, out);
  if (console_arg_command(&args,"hubirq")) {SHOW(usb, hub_notification);return COMMAND_CONTINUE;}
  if (console_arg_word(&args,"hubports") && console_arg_command(&args,"cached")) {
    if (!text(out,"Cached notification evidence; use bare hubports to request fresh reads.\r\n"))return COMMAND_OUTPUT_ERROR;
    for (uint32_t i = 0;i<4;i++) {
      orgos_usb_hub_cached_result_t r = orgos_usb_get_hub_cached(i);
      if (!r.call.status && r.result == OBS_ABSENT) {
        if (!formatted(out,"  Hub port %u: no cached notification.\r\n", i+1))return COMMAND_OUTPUT_ERROR;
        continue;
      }
      shown_t shown = print_usb_hub_cached(out, &r);if (shown != SHOWN)return finish(shown);
    }
    return COMMAND_CONTINUE;
  }
  if (console_arg_word(&args,"changes")) {
    bool dump = console_arg_command(&args,"dump");
    if (!dump && !console_arg_end(args) && !console_arg_command(&args,"status"))
      return message(out,"Usage: usb changes [status|dump]\r\n");
    orgos_usb_history_result_t h = orgos_usb_get_history();
    shown_t shown = print_usb_history(out, &h);if (shown != SHOWN)return finish(shown);
    if (!dump || !h.info.retained)return COMMAND_CONTINUE;
    uint64_t sequence = h.info.oldest, boundary = h.info.latest;
    // Freeze both bounds; do not follow continuously arriving notifications.
    for (uint32_t i = 0;i<h.info.retained && sequence <= boundary;i++) {
      SHOW(usb, history_record, sequence);
      if (sequence == UINT64_MAX)break;
      sequence++;
    }
    return COMMAND_CONTINUE;
  }
  if (console_arg_command(&args,"resources")) {
    SHOW(usb, resources);SHOW(usb, resource_detail);return COMMAND_CONTINUE;
  }
  if (console_arg_word(&args,"transfers")) {
    uint32_t g;if (!generation(args, &g))return message(out,"Usage: usb transfers <generation>\r\n");
    SHOW(usb, transfers, g);return COMMAND_CONTINUE;
  }
  if (console_arg_word(&args,"recover")) {
    uint32_t g;if (!console_arg_word(&args,"status") || !generation(args, &g))
      return message(out,"Usage: usb recover status <generation>\r\n");
    SHOW(usb, recovery, g);return COMMAND_CONTINUE;
  }
  if (console_arg_word(&args,"lifecycle")) {
    uint32_t g;if (!console_arg_word(&args,"status") || !generation(args, &g))
      return message(out,"Usage: usb lifecycle status <generation>\r\n");
    SHOW(usb, lifecycle, g);return COMMAND_CONTINUE;
  }
  if (console_arg_word(&args,"test")) {
    uint32_t g;
    if (console_arg_word(&args,"midiin") && console_arg_word(&args,"status") && generation(args, &g)) {
      SHOW(usb, midi_in_transport, g);return COMMAND_CONTINUE;
    }
    return message(out,"Usage: usb test midiin status <generation> (execution remains in EL1)\r\n");
  }
  if (!console_arg_end(args))return message(out,"Usage: usb [state|events|topology|devices|enumstate|hubirq|hubports|changes|resources|transfers|auto|recover|lifecycle]\r\n");
  SHOW(usb, controller);return COMMAND_CONTINUE;
}
static console_command_result_t midi_auto(const char *args,
    console_command_output_t out) {
  bool on = console_arg_command(&args, "on");
  if (on || console_arg_command(&args, "off")) {
    orgos_midi_auto_set_result_t r = orgos_midi_set_auto_enabled(on);
    if (r.call.status == SYSCALL_EACCES)
      return message(out, "MIDI attachment policy permission denied.\r\n");
    if (r.call.status || r.result != OBS_PRESENT)
      return finish(unavailable(out, r.call, r.result));
    if (!text(out, on ? "Automatic MIDI attachment: ON; foreground admission enabled.\r\n" :
        "Automatic MIDI attachment: OFF; existing owners and explicit opens remain.\r\n"))
      return COMMAND_OUTPUT_ERROR;
    return formatted(out, "  Owner operation: %llu us (UART excluded).\r\n",
        (unsigned long long)r.owner_us) ? COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
  }
  if (console_arg_command(&args, "detail")) {
    orgos_midi_auto_detail_result_t r = orgos_midi_get_auto_detail();
    if (r.call.status || r.result != OBS_PRESENT)
      return finish(unavailable(out, r.call, r.result));
    return formatted(out, "Last automatic attachment generation: %u\r\n",
        r.last_generation) ? COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
  }
  if (!console_arg_end(args) && !console_arg_command(&args, "status"))
    return message(out, "Usage: midi auto [status|detail|on|off]\r\n");
  orgos_midi_auto_result_t r = orgos_midi_get_auto_status();
  if (r.call.status || r.result != OBS_PRESENT)
    return finish(unavailable(out, r.call, r.result));
  if (!text(out, "Automatic MIDI attachment (policy and aggregate progress):\r\n"))
    return COMMAND_OUTPUT_ERROR;
  if (!formatted(out, "  enabled: %s\r\n", r.info.enabled ? "Yes" : "No"))
    return COMMAND_OUTPUT_ERROR;
  if (!formatted(out, "  attempts: %llu\r\n", (unsigned long long)r.info.attempts))
    return COMMAND_OUTPUT_ERROR;
  if (!formatted(out, "  input started: %llu\r\n", (unsigned long long)r.info.input_started))
    return COMMAND_OUTPUT_ERROR;
  if (!formatted(out, "  input skipped: %llu\r\n", (unsigned long long)r.info.input_skipped))
    return COMMAND_OUTPUT_ERROR;
  if (!formatted(out, "  input failed: %llu\r\n", (unsigned long long)r.info.input_failed))
    return COMMAND_OUTPUT_ERROR;
  if (!formatted(out, "  output started: %llu\r\n", (unsigned long long)r.info.output_started))
    return COMMAND_OUTPUT_ERROR;
  if (!formatted(out, "  output skipped: %llu\r\n", (unsigned long long)r.info.output_skipped))
    return COMMAND_OUTPUT_ERROR;
  if (!formatted(out, "  output failed: %llu\r\n", (unsigned long long)r.info.output_failed))
    return COMMAND_OUTPUT_ERROR;
  if (!formatted(out, "  input retries: %llu\r\n", (unsigned long long)r.info.input_retries))
    return COMMAND_OUTPUT_ERROR;
  if (!formatted(out, "  output retries: %llu\r\n", (unsigned long long)r.info.output_retries))
    return COMMAND_OUTPUT_ERROR;
  if (!formatted(out, "  input terminal: %llu\r\n", (unsigned long long)r.info.input_terminal))
    return COMMAND_OUTPUT_ERROR;
  if (!formatted(out, "  output terminal: %llu\r\n", (unsigned long long)r.info.output_terminal))
    return COMMAND_OUTPUT_ERROR;
  if (!formatted(out, "  input pending: %llu\r\n", (unsigned long long)r.info.input_pending))
    return COMMAND_OUTPUT_ERROR;
  if (!formatted(out, "  output pending: %llu\r\n", (unsigned long long)r.info.output_pending))
    return COMMAND_OUTPUT_ERROR;
  return COMMAND_CONTINUE;
}

console_command_result_t console_midi_observe(const char *args, console_command_output_t out) {
  if (console_arg_word(&args, "auto")) return midi_auto(args, out);
  if (console_arg_word(&args,"rx")) {
    uint32_t g;if (!console_arg_word(&args,"status") || !generation(args, &g))
      return message(out,"Usage: midi rx status <generation>\r\n");
    SHOW(midi, receiver, g);SHOW(usb, midi_in_transport, g);return COMMAND_CONTINUE;
  }
  if (console_arg_word(&args,"input")) {
    uint32_t g;if (!console_arg_word(&args,"status") || !generation(args, &g))
      return message(out,"Usage: midi input status <generation>\r\n");
    orgos_midi_input_result_t r = orgos_midi_get_input(g);
    shown_t shown = print_midi_input(out, &r);if (shown != SHOWN)return finish(shown);
    for (uint32_t cable = 0;cable<r.info.cables;cable++)SHOW(midi, input_cable, g, cable);
    return COMMAND_CONTINUE;
  }
  if (console_arg_word(&args,"output")) {
    if (console_arg_command(&args,"losses")) {SHOW(midi, output_losses);return COMMAND_CONTINUE;}
    uint32_t g;if (!console_arg_word(&args,"status") || !generation(args, &g))
      return message(out,"Usage: midi output [status <generation>|losses]\r\n");
    SHOW(midi, output, g);return COMMAND_CONTINUE;
  }
  return message(out,"Usage: midi rx status g | input status g | output status g | output losses\r\n");
}
