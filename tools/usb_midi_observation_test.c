#include "process_reference_model.h"
// Fixed native protocol fixture. Contexts and hardware observations are modeled;
// production handlers, live instance grant checks, codecs and presentation run here.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <orgos/usb.h>
#include <orgos/midi.h>
#include "ipc_internal.h"
#include "el0_context.h"
#include <orgos/ipc.h>
#include "application_authority.h"
#include "usb_enumerate.h"
#include "usb_hub.h"
#include "usb.h"
#include "midi_input.h"
#include "midi_auto.h"
#include "midi_output.h"
#include "usb_midi_rx.h"
#include "xhci.h"
#include "pcie.h"
#include "../userspace/applications/console/usb_midi_commands.h"
#include "../userspace/applications/console/midi_commands.h"
bool usb_get_init_info(usb_init_info_t *i) {
  *i=(usb_init_info_t){.root_port=1,.slot_id=1,.address=1,.speed=3};
  return true;
}
bool usb_hub_get_init_info(usb_hub_init_info_t *i) {
  *i=(usb_hub_init_info_t){.ports=4};return true;
}
bool usb_service_available(void) {return false;}
static el0_context_info_t contexts[PROCESS_CAPACITY];
static unsigned int sender, backend_calls;
static int claim = -1, corrupt = -1, delta;
static uint64_t incarnation = 1;
static uint32_t generation = 7;
static unsigned char replacement;
static bool force_error;
static orgos_ipc_result_t forced;
bool el0_context_foreground_quiescent(void) {return claim<0;}
bool el0_context_get_info(unsigned int id, el0_context_info_t *i) {
  if (id >= PROCESS_CAPACITY)return false;*i = contexts[id];return true;
}
bool el0_context_instance_live(unsigned int id, uint64_t instance) {
  return id<PROCESS_CAPACITY && instance && contexts[id].instance == instance &&
      contexts[id].lifetime == EL0_INSTANCE_LIVE;
}
bool el0_context_syscall_owned(unsigned int id) {return claim == (int)id;}
bool el0_context_user_memory_ready(unsigned int id) {return id<PROCESS_CAPACITY;}
bool pcie_xhci_ready(void) {backend_calls++;return false;}
bool usb_managed_record_identity(unsigned int n, uint64_t *i) {
  *i = n == 0?incarnation:0;return n == 0;
}
bool usb_get_device_at(unsigned int n, usb_device_t *i) {
  backend_calls++;if (n)return false;
  *i = (usb_device_t){.generation = generation, .slot_id = 2, .root_port = 1,
    .parent_slot = 1, .parent_port = 1, .state = USB_DEVICE_FAILED};return true;
}
bool usb_get_device_by_generation(uint32_t g, usb_device_t *i) {
  if (!g || g != generation)return false;return usb_get_device_at(0, i);
}
bool usb_get_device_by_slot(uint8_t n, usb_device_t *i) {
  if (n != 2)return false;return usb_get_device_at(0, i);
}
bool usb_get_enumeration_at(unsigned int n, usb_enum_info_t *i) {
  if (n)return false;*i = (usb_enum_info_t){.result = USB_ENUM_DEVICE_NOT_FOUND,
    .stage = USB_ENUM_STAGE_DISCOVER};return true;
}
static midi_input_info_t input = {.cables = 16, .attached = true, .queue_depth = 3,
  .queue_peak = 4, .pending_aborts = 1, .fifo_losses = 9,
  .cable = {[15] = {.queue_depth = 3, .queue_peak = 4, .pending_abort = true,
    .data_lost = true, .overflow_packets = 9, .dropped_packets = 10}}};
bool midi_input_get_info(uint32_t g, midi_input_info_t *i) {
  assert(g == generation);backend_calls++;*i = input;return true;
}
bool midi_output_loss_get_info(midi_output_loss_info_t *i) {
  backend_calls++;*i = (midi_output_loss_info_t){.not_submitted = 13,
    .submitted_unconfirmed = 7, .loss_events = 2, .last_generation = 3,
    .last_state = MIDI_OUTPUT_FAILED, .last_not_submitted = 5,
    .last_submitted_unconfirmed = 2};return true;
}
static xhci_downstream_transfer_state_t transfer = {.slot_id = 2, .ep0_active = true,
  .ep0_submitted = true, .ep0_uncertain = true, .bulk_out_waiter_pending = true};
bool xhci_downstream_transfer_state(uint8_t slot, xhci_downstream_transfer_state_t *i) {
  assert(slot == 2);backend_calls++;*i = transfer;return true;
}
bool xhci_resource_get_info(xhci_resource_info_t *i) {
  backend_calls++;*i = (xhci_resource_info_t){.downstream_capacity = 4,
    .downstream_free = 2, .downstream_owned = 2};return true;
}
ipc_result_t ipc_usb(unsigned int id, uint64_t op, const unsigned char *r,
    size_t n, unsigned char *p, size_t cap) {
  (void)id;(void)op;(void)r;(void)n;(void)p;(void)cap;
  return (ipc_result_t){SYSCALL_ENOSYS, 0};
}
orgos_ipc_result_t orgos_ipc_call(uint64_t endpoint, uint64_t operation,
    const void *request, size_t length, void *reply, size_t capacity) {
  assert(endpoint == 4 || endpoint == 7);
  if (force_error)return forced;
  claim = (int)sender;contexts[sender].state = EL0_CONTEXT_SYSCALL;
  ipc_result_t r = endpoint == 4?ipc_usb_service(sender, operation, request, length, reply, capacity):
      ipc_midi_observation(sender, operation, request, length, reply, capacity);
  claim = -1;contexts[sender].state = EL0_CONTEXT_YIELDED;
  if (!r.status && corrupt >= 0 && (size_t)corrupt<r.length)
    ((unsigned char *)reply)[corrupt] = replacement;
  return (orgos_ipc_result_t){r.status, r.length+delta};
}
static bool output_present;
static midi_output_state_t observed_output;
bool midi_output_get_info(uint32_t g, midi_output_info_t *info) {
  backend_calls++;
  if (!output_present) return false;
  *info = (midi_output_info_t){.generation=g, .state=observed_output,
    .slot_id=2, .cables=1};
  return true;
}
bool pcie_xhci_get_command(uint16_t *command) { backend_calls++; return 0; }
void usb_auto_observation(uint16_t *pending, uint8_t *next_port) { backend_calls++; *pending = 0;*next_port = 1; }
bool usb_cached_hub_port_get(uint8_t port, usb_history_record_t *info) { backend_calls++; return 0; }
bool usb_cached_port_get(uint8_t port, usb_cached_port_info_t *info) { backend_calls++; return 0; }
bool usb_cached_selection_get(usb_auto_enum_select_info_t *info,
    uint64_t *observed_us) { backend_calls++; return 0; }
bool usb_enumeration_recovery_inspect_generation(
    uint32_t generation, usb_recovery_info_t *info) { backend_calls++; return 0; }
bool usb_get_port_monitor_info(usb_port_monitor_info_t *result) { backend_calls++; return 0; }
static usb_history_info_t history = {.oldest=(1ULL << 40) + 1,
  .latest=(1ULL << 40) + 2, .retained=2, .displaced=9,
  .acknowledgements=11, .errors=3, .last_error_port=4, .failed=true};
void usb_history_get_info(usb_history_info_t *info) {
  backend_calls++; *info = history;
}
usb_history_result_t usb_history_inspect(uint64_t sequence,
    usb_history_record_t *record) { backend_calls++; return USB_HISTORY_FUTURE; }
bool usb_lifecycle_get_run_info_generation(
    uint32_t generation, usb_lifecycle_run_info_t *info) { backend_calls++; return 0; }
bool usb_lifecycle_inspect_generation(
    uint32_t generation, usb_lifecycle_info_t *info) { backend_calls++; return 0; }
bool usb_midi_rx_get_info(uint32_t generation, usb_midi_rx_info_t *info) { backend_calls++; return 0; }
bool xhci_bulk_in_stream_get_stats( uint8_t slot_id,
    xhci_bulk_in_stream_stats_t *result) { backend_calls++; return 0; }
bool xhci_event_get_stats(xhci_event_stats_t *stats) { backend_calls++; return 0; }
bool xhci_get_state(xhci_state_t *state) { backend_calls++; return 0; }
bool xhci_hub_notify_get_info(xhci_hub_notify_info_t *info) { backend_calls++; return 0; }
bool xhci_port_count(uint8_t *count) { backend_calls++; return 0; }
bool xhci_port_read(uint8_t number, xhci_port_t *port) { backend_calls++; return 0; }
bool xhci_probe(xhci_info_t *info) { backend_calls++; return 0; }
bool xhci_protocol_get(unsigned int index, xhci_protocol_t *protocol,
    bool *found) { backend_calls++; return 0; }

static void shape(unsigned int endpoint, uint64_t op, size_t length, size_t size,
    bool restricted) {
  unsigned char request[24] = {0}, guard[258], before[258];
  if (length)request[0] = 1;
  memset(guard, 0xa5, sizeof(guard));memcpy(before, guard, sizeof(guard));
  ipc_result_t (*handler)(unsigned int, uint64_t, const unsigned char *, size_t,
      unsigned char *, size_t) = endpoint == 4?ipc_usb_service:ipc_midi_observation;
  claim = 0;contexts[0].state = EL0_CONTEXT_SYSCALL;
  ipc_result_t r;
  r = handler(0, op|(1ULL<<32), request, length, guard+1, size);
  assert(r.status == SYSCALL_ENOSYS && !r.length && !memcmp(guard, before, 258));
  for (size_t n = 0;n <= 24;n++) {
    if (n == length)continue;
    r = handler(0, op, request, n, guard+1, size);
    assert(r.status == SYSCALL_EINVAL && !r.length && !memcmp(guard, before, 258));
  }
  r = handler(0, op, request, length, guard+1, size-1);
  assert(r.status == SYSCALL_ENOBUFS && !r.length && !memcmp(guard, before, 258));
  if (length && !(endpoint == 4 && op == 15)) {
    request[length-1] = 1;
    r = handler(0, op, request, length, guard+1, size);
    // Record requests use the last eight bytes for a nonzero incarnation.
    if (!(endpoint == 4 && (op == 10 || op == 11)))
      assert(r.status == SYSCALL_EINVAL && !r.length);
    memset(request, 0, sizeof(request));request[0] = 1;
  }
  if (endpoint == 4 && (op == 10 || op == 11))request[8] = 1;
  r = handler(0, op, request, length, guard+1, size);
  assert(!r.status && r.length == size && guard[0] == 0xa5 && guard[size+1] == 0xa5);
  for (unsigned int i = 5;i<9;i++)assert(!guard[i]); // reserved header
  if (guard[1] != OBS_PRESENT)
    for (size_t i = 9;i <= size;i++)assert(!guard[i]);
  contexts[1].state = EL0_CONTEXT_SYSCALL;claim = 1;
  memset(guard, 0xa5, sizeof(guard));unsigned int count = backend_calls;
  r = handler(1, op, request, length, guard+1, size);
  if (restricted)assert(r.status == SYSCALL_EACCES && !r.length &&
      backend_calls == count && !memcmp(guard, before, 258));
  else assert(!r.status);
  claim = -1;contexts[0].state = EL0_CONTEXT_YIELDED;
  contexts[1].state = EL0_CONTEXT_YIELDED;
}
static char output[16384];
static size_t used;
static bool sink_failed;
static bool emit(const char *p, size_t n) {
  if (sink_failed)return false;
  assert(used+n<sizeof(output));memcpy(output+used, p, n);used+=n;
  output[used] = 0;return true;
}

int main(void) {
  for (unsigned int i = 0;i<2;i++)contexts[i] = (el0_context_info_t){
    .instance = 10+i, .lifetime = EL0_INSTANCE_LIVE,
    .workload = EL0_WORKLOAD_APPLICATION, .state = EL0_CONTEXT_READY};
  assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(0)));
  shape(4, 24, 0, 56, false);
  assert(orgos_usb_get_hub_topology().info.downstream_ports==4);
  shape(4, 2, 0, 88, false);
  assert(!orgos_usb_get_controller().call.status);
  shape(4, 3, 0, 88, true);
  assert(!orgos_usb_get_controller_raw().call.status);
  shape(4, 4, 0, 160, false);
  assert(!orgos_usb_get_events().call.status);
  shape(4, 5, 0, 64, true);
  assert(!orgos_usb_get_event_raw().call.status);
  shape(4, 6, 8, 72, false);
  assert(!orgos_usb_get_protocol(0).call.status);
  shape(4, 7, 8, 136, false);
  assert(!orgos_usb_get_root_port(0).call.status);
  shape(4, 8, 8, 32, true);
  assert(!orgos_usb_get_root_port_raw(0).call.status);
  shape(4, 9, 8, 120, false);
  assert(!orgos_usb_get_device(0).call.status);
  shape(4, 10, 16, 184, true);
  assert(!orgos_usb_get_enumeration(0, incarnation).call.status);
  shape(4, 11, 16, 128, true);
  assert(!orgos_usb_get_enumeration_midi(0, incarnation).call.status);
  shape(4, 12, 0, 80, true);
  assert(!orgos_usb_get_hub_notification().call.status);
  shape(4, 13, 8, 64, true);
  assert(!orgos_usb_get_hub_cached(0).call.status);
  shape(4, 14, 0, 80, false);
  assert(!orgos_usb_get_history().call.status);
  shape(4, 15, 8, 56, true);
  assert(!orgos_usb_get_history_record(1).call.status);
  shape(4, 16, 0, 128, false);
  assert(!orgos_usb_get_resources().call.status);
  shape(4, 17, 0, 80, true);
  assert(!orgos_usb_get_resource_detail().call.status);
  shape(4, 18, 8, 192, true);
  assert(!orgos_usb_get_transfers(generation).call.status);
  shape(4, 19, 8, 112, true);
  assert(!orgos_usb_get_midi_in_transport(generation).call.status);
  shape(4, 20, 0, 112, true);
  assert(!orgos_usb_get_auto_ports().call.status);
  shape(4, 21, 8, 104, true);
  assert(!orgos_usb_get_auto_port(0).call.status);
  shape(4, 22, 8, 80, true);
  assert(!orgos_usb_get_recovery(generation).call.status);
  shape(4, 23, 8, 176, true);
  assert(!orgos_usb_get_lifecycle(generation).call.status);
  shape(7, 0, 8, 104, true);
  assert(!orgos_midi_get_receiver(generation).call.status);
  shape(7, 1, 8, 160, true);
  assert(!orgos_midi_get_input(generation).call.status);
  shape(7, 2, 16, 80, true);
  assert(!orgos_midi_get_input_cable(generation, 15).call.status);
  shape(7, 3, 8, 176, true);
  assert(!orgos_midi_get_output(generation).call.status);
  shape(7, 4, 0, 88, true);
  assert(!orgos_midi_get_output_losses().call.status);

  usb_history_info_t saved_history = history;
  for (unsigned int i=0;i<2;i++) {
    orgos_usb_history_result_t h = orgos_usb_get_history();
    assert(!h.call.status && !h.call.bad_reply && h.result == OBS_PRESENT &&
        h.info.oldest == (1ULL << 40) + 1 && h.info.latest == (1ULL << 40) + 2 &&
        h.info.retained == 2 && h.info.displaced == 9 && !h.info.exhausted &&
        h.info.acknowledgements == 11 && h.info.errors == 3 &&
        h.info.last_error_port == 4 && h.info.failed &&
        !memcmp(&history, &saved_history, sizeof(history)));
  }
  for (delta=-1;delta<=1;delta+=2)
    assert(orgos_usb_get_history().call.bad_reply);
  delta=0;
  output_present=true;
  const midi_output_state_t states[] = {MIDI_OUTPUT_IDLE, MIDI_OUTPUT_RUNNING,
    MIDI_OUTPUT_DISCONNECTED, MIDI_OUTPUT_FAILED};
  for (unsigned int i=0;i<4;i++) {
    observed_output=states[i];
    orgos_midi_output_result_t o = orgos_midi_get_output(generation);
    assert(!o.call.status && !o.call.bad_reply && o.result == OBS_PRESENT &&
        o.info.state == i && o.info.generation == generation);
  }
  corrupt=16;replacement=4;
  assert(orgos_midi_get_output(generation).call.bad_reply);corrupt=-1;
  corrupt=56;replacement=4;
  assert(orgos_midi_get_output_losses().call.bad_reply);corrupt=-1;
  output_present=false;

  orgos_usb_device_result_t device = orgos_usb_get_device(0);
  assert(device.result == OBS_PRESENT && device.info.incarnation == 1 &&
      device.info.generation == 7 && device.info.state == 6 && !device.info.enumerated);
  incarnation++;
  assert(orgos_usb_get_enumeration(0, device.info.incarnation).result == OBS_STALE);
  assert(orgos_usb_get_enumeration(0, incarnation).result == OBS_PRESENT);
  generation++;
  unsigned int before_calls = backend_calls;
  assert(orgos_usb_get_transfers(7).result == OBS_STALE &&
      orgos_midi_get_input(7).result == OBS_STALE && backend_calls == before_calls);
  midi_input_info_t original = input;
  for (unsigned int i = 0;i<3;i++) {
    orgos_midi_input_result_t r = orgos_midi_get_input(generation);
    orgos_midi_input_cable_result_t c = orgos_midi_get_input_cable(generation, 15);
    assert(r.result == OBS_PRESENT && r.info.port_filtered == 1 &&
        r.info.queue_depth == 3 && r.info.fifo_losses == 9);
    assert(c.result == OBS_PRESENT && c.info.pending_abort && c.info.overflow_packets == 9);
    assert(!memcmp(&input, &original, sizeof(input)));
    orgos_usb_transfers_result_t t = orgos_usb_get_transfers(generation);
    assert(t.result == OBS_PRESENT && t.info.ep0_uncertain && !t.info.quiesced &&
        transfer.ep0_uncertain && transfer.bulk_out_waiter_pending);
    orgos_midi_output_losses_result_t l = orgos_midi_get_output_losses();
    assert(l.result == OBS_PRESENT && l.info.not_submitted == 13 &&
        l.info.submitted_unconfirmed == 7 && l.info.last_generation == 3 &&
        l.info.last_state == 3);
  }
  assert(orgos_midi_get_input_cable(generation, 16).call.status == SYSCALL_EINVAL);
  // Client rejection of reserved bits, booleans, result and transport shapes.
  int offsets[] = {4, 8+2*8, 0};
  for (unsigned int i = 0;i<3;i++) {
    corrupt = offsets[i];replacement = i == 1?2:255;
    assert(orgos_midi_get_input(generation).call.bad_reply);
  }
  corrupt = -1;delta = 1;assert(orgos_midi_get_input(generation).call.bad_reply);
  delta = -1;assert(orgos_midi_get_input(generation).call.bad_reply);delta = 0;
  force_error = true;forced = (orgos_ipc_result_t){SYSCALL_EACCES, 0};
  assert(orgos_midi_get_input(generation).call.status == SYSCALL_EACCES);
  forced.length = 1;assert(orgos_midi_get_input(generation).call.bad_reply);
  forced = (orgos_ipc_result_t){99, 0};assert(orgos_midi_get_input(generation).call.bad_reply);
  force_error = false;
  assert(console_usb_observe("enumstate record 0", emit) == COMMAND_CONTINUE);
  assert(strstr(output,"enumeration (retained)") && strstr(output,"incarnation"));
  used = 0;output[0] = 0;
  assert(console_midi_observe("input status 8", emit) == COMMAND_CONTINUE);
  assert(strstr(output,"Counts only") && !strstr(output,"Last event"));
  used = 0;output[0] = 0;
  assert(console_midi_observe("output losses", emit) == COMMAND_CONTINUE);
  printf("Native EL0 formatter example (modeled counters, not Pi execution):\n%s", output);
  sink_failed = true;
  assert(console_midi_observe("output losses", emit) == COMMAND_OUTPUT_ERROR);
  sink_failed = false;
  before_calls = backend_calls;
  assert(console_usb_observe("enumstate record 4", emit) == COMMAND_CONTINUE);
  assert(backend_calls == before_calls);
  contexts[0].lifetime = EL0_INSTANCE_TERMINATED;
  assert(orgos_midi_get_output_losses().call.status == SYSCALL_EACCES);
  contexts[0].lifetime = EL0_INSTANCE_LIVE;contexts[0].instance++;
  assert(orgos_midi_get_output_losses().call.status == SYSCALL_EACCES);
  assert(!orgos_usb_get_resources().call.status);
  puts("USB/MIDI observations: PASS (wire, clients, live grants, replacement, non-consuming stats)");
}

bool midi_auto_get_info(midi_auto_info_t *info) {(void)info;return false;}
void midi_auto_set_enabled(bool enabled) {(void)enabled;assert(false);}

uint64_t timer_now_us(void) {static uint64_t tick;return ++tick;}

ipc_result_t ipc_usb_requests(unsigned int id, uint64_t op,
    const unsigned char *q, size_t n, unsigned char *p, size_t cap) {
  (void)id;(void)op;(void)q;(void)n;(void)p;(void)cap;assert(false);
  return (ipc_result_t){SYSCALL_ENOSYS,0};
}

ipc_result_t ipc_midi_ports(unsigned int sender, uint64_t op,
    const unsigned char *q, size_t n, unsigned char *r, size_t cap) {
  (void)sender; (void)op; (void)q; (void)n; (void)r; (void)cap;
  assert(!"observation fixture unexpectedly entered MIDI ownership");
  return (ipc_result_t){SYSCALL_ENOSYS, 0};
}

ipc_result_t ipc_midi_io(unsigned int sender,uint64_t op,const unsigned char *q,
    size_t n,unsigned char *r,size_t cap) {
  (void)sender;(void)op;(void)q;(void)n;(void)r;(void)cap;
  assert(!"observation fixture entered MIDI I/O");
  return (ipc_result_t){SYSCALL_ENOSYS,0};
}
