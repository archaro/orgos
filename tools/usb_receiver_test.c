// Actual receiver/codec with modeled device identities and completed transfers.
#include <assert.h>
#include <stdio.h>
#include "usb.h"
#include "usb_enumerate.h"
#include "usb_midi_rx.h"

#define FIXTURE_TRANSFERS 16U
typedef struct {
  usb_device_t device;
  xhci_bulk_in_stream_stats_t stream;
  xhci_bulk_in_info_t transfers[FIXTURE_TRANSFERS];
  unsigned int head, count, reads, starts;
  uint32_t packet;
  bool bad_slot_lookup, bad_connection_lookup;
} source_t;
static source_t sources[USB_MANAGED_DEVICE_CAPACITY];
static bool available = true;
static unsigned int delivered, allowance, callbacks;
static uint32_t consumer_generation, next_generation;
static int consumer_context;

static source_t *by_slot(uint8_t slot) {
  for (unsigned int i = 0; i < USB_MANAGED_DEVICE_CAPACITY; i++)
    if (sources[i].device.slot_id == slot) return &sources[i];
  assert(false);
  return NULL;
}
bool usb_service_available(void) { return available; }
bool usb_get_device_at(unsigned int i, usb_device_t *out) {
  if (i >= USB_MANAGED_DEVICE_CAPACITY || !sources[i].device.generation)
    return false;
  *out = sources[i].device;
  return true;
}
bool usb_get_device_by_slot(uint8_t slot, usb_device_t *out) {
  source_t *s = by_slot(slot);
  *out = s->device;
  if (s->bad_slot_lookup) out->generation++;
  return true;
}
bool usb_get_device_by_connection(uint8_t root, uint8_t hub, uint8_t port,
    usb_device_t *out) {
  for (unsigned int i = 0; i < USB_MANAGED_DEVICE_CAPACITY; i++) {
    source_t *s = &sources[i];
    if (s->device.root_port != root || s->device.parent_slot != hub ||
        s->device.parent_port != port) continue;
    *out = s->device;
    if (s->bad_connection_lookup) out->slot_id++;
    return true;
  }
  return false;
}
bool usb_get_enumeration_generation(uint32_t g, usb_enum_info_t *out) {
  for (unsigned int i = 0; i < USB_MANAGED_DEVICE_CAPACITY; i++) {
    source_t *s = &sources[i];
    if (s->device.generation != g) continue;
    *out = (usb_enum_info_t){.result=USB_ENUM_OK,
      .slot_id=s->device.slot_id, .hub_port=s->device.parent_port,
      .midi={.in_found=true, .bulk_in_jacks=1}};
    return true;
  }
  return false;
}
bool xhci_bulk_in_stream_get_stats(uint8_t slot,
    xhci_bulk_in_stream_stats_t *out) {
  source_t *s = by_slot(slot);
  *out = s->stream;
  return true;
}
xhci_bulk_in_arm_result_t xhci_bulk_in_stream_start(uint8_t slot) {
  source_t *s = by_slot(slot);
  assert(!s->stream.started);
  s->stream.started = true;
  s->starts++;
  return XHCI_BULK_IN_ARM_OK;
}
bool xhci_bulk_in_stream_read(uint8_t slot, xhci_bulk_in_info_t *out) {
  source_t *s = by_slot(slot);
  if (!s->count) return false;
  *out = s->transfers[s->head];
  s->head = (s->head + 1U) % FIXTURE_TRANSFERS;
  s->count--;
  s->reads++;
  return true;
}
static xhci_bulk_in_info_t *offer(source_t *s, unsigned int count) {
  assert(count <= XHCI_BULK_IN_MAX_DATA / 4U && s->count < FIXTURE_TRANSFERS);
  unsigned int tail = (s->head + s->count++) % FIXTURE_TRANSFERS;
  xhci_bulk_in_info_t *t = &s->transfers[tail];
  *t = (xhci_bulk_in_info_t){.slot_id=s->device.slot_id,
    .transfer_trb=0x1000, .event_parameter=0x1000, .requested=64,
    .received=count * 4U, .residual=64U - count * 4U,
    .completion_code=count == 16 ? 1 : 13};
  for (unsigned int i = 0; i < count; i++) {
    t->data[4U * i] = 0x0b;
    t->data[4U * i + 1U] = 0xbf;
    t->data[4U * i + 2U] = 0x66;
    t->data[4U * i + 3U] = s->packet++ % 128U;
  }
  return t;
}
static bool consume(uint32_t g, const usb_midi_event_t *e, void *context) {
  assert(g == consumer_generation && context == &consumer_context);
  assert(e->cable == 0 && e->cin == 0xb && e->length == 3 &&
      e->data[0] == 0xbf && e->data[1] == 0x66 &&
      e->data[2] == delivered % 128U);
  callbacks++;
  if (!allowance) return false;
  allowance--;
  delivered++;
  return true;
}
static usb_midi_rx_info_t inspect(uint32_t g) {
  usb_midi_rx_info_t info;
  assert(usb_midi_rx_get_info(g, &info) && info.generation == g &&
      info.discard_unclaimed);
  return info;
}
static source_t *replace(unsigned int index) {
  source_t *s = &sources[index];
  uint32_t next = ++next_generation;
  s->device.generation = next;
  // Model lifecycle retirement before reuse; this is not proof of DMA safety.
  usb_midi_rx_service();
  *s = (source_t){.device={.generation=next, .root_port=1, .parent_slot=1,
    .parent_port=index + 1U, .slot_id=index + 2U, .state=USB_DEVICE_ACTIVE}};
  return s;
}
static void start(source_t *s) {
  assert(usb_midi_rx_start_auto_generation(s->device.generation));
  assert(!usb_midi_rx_start_auto_generation(s->device.generation));
  assert(s->starts == 1);
}

int main(void) {
  source_t *s = replace(0);
  uint32_t g = s->device.generation;
  available = false;
  assert(!usb_midi_rx_start_auto_generation(g));
  available = true;
  s->stream.started = true;
  assert(!usb_midi_rx_start_auto_generation(g) && !s->starts);
  s->stream.started = false;
  s->bad_slot_lookup = true;
  assert(!usb_midi_rx_start_auto_generation(g));
  s->bad_slot_lookup = false;
  s->bad_connection_lookup = true;
  assert(!usb_midi_rx_start_auto_generation(g));
  s->bad_connection_lookup = false;
  start(s);

  // Without a subscriber, each pass discards at most 64 decoded packets.
  for (unsigned int i = 0; i < 5; i++) offer(s, 16);
  usb_midi_rx_service();
  usb_midi_rx_info_t info = inspect(g);
  assert(info.unclaimed_dropped == 64 && !info.queue_depth && !info.staged &&
      s->reads == 4 && s->count == 1);
  usb_midi_rx_service();
  assert(inspect(g).unclaimed_dropped == 80 && s->reads == 5);

  // Actual FIFO and staging boundaries: 63 + 16 packets, callback refuses.
  s->packet = 0;
  consumer_generation = g;
  assert(usb_midi_rx_subscribe(g, consume, &consumer_context));
  assert(!usb_midi_rx_subscribe(g, consume, &consumer_context));
  for (unsigned int i = 0; i < 3; i++) offer(s, 16);
  offer(s, 15);
  offer(s, 16);
  usb_midi_rx_service();
  info = inspect(g);
  assert(info.queue_depth == 64 && info.queue_peak == 64 && info.staged == 15 &&
      !delivered && callbacks == 1);
  unsigned int reads = s->reads;
  usb_midi_rx_service();
  assert(s->reads == reads && inspect(g).staged == 15 && callbacks == 2);
  allowance = 1;
  usb_midi_rx_service();
  assert(delivered == 1 && inspect(g).queue_depth == 63);
  usb_midi_rx_service();
  assert(inspect(g).queue_depth == 64 && inspect(g).staged == 14);
  for (unsigned int pass = 0; pass < 20 && delivered < 79; pass++) {
    allowance = 5;
    usb_midi_rx_service();
  }
  info = inspect(g);
  assert(delivered == 79 && info.events == 79 && !info.queue_depth && !info.staged);

  // Detach/reattach drops the former subscriber's queued and staged packets.
  allowance = 0;
  for (unsigned int i = 0; i < 3; i++) offer(s, 16);
  offer(s, 15);
  offer(s, 16);
  usb_midi_rx_service();
  assert(inspect(g).queue_depth == 64 && inspect(g).staged == 15);
  assert(!usb_midi_rx_unsubscribe(g, consume, NULL));
  assert(usb_midi_rx_unsubscribe(g, consume, &consumer_context));
  assert(usb_midi_rx_subscribe(g, consume, &consumer_context));
  info = inspect(g);
  assert(!info.queue_depth && !info.staged && info.unclaimed_dropped == 159);
  delivered = s->packet;
  allowance = 16;
  offer(s, 16);
  usb_midi_rx_service();
  assert(delivered == s->packet);

  // Replacement invalidates the old owner before consuming more transfers.
  offer(s, 16);
  reads = s->reads;
  unsigned int called = callbacks;
  s->device.generation = ++next_generation;
  usb_midi_rx_service();
  assert(inspect(g).state == USB_MIDI_RX_DISCONNECTED && s->reads == reads &&
      callbacks == called && !usb_midi_rx_start_auto_generation(g + 1U));
  s->stream = (xhci_bulk_in_stream_stats_t){0};
  s->head = s->count = 0;
  s->starts = 0;
  start(s);
  assert(!usb_midi_rx_get_info(g, &info));
  assert(!usb_midi_rx_unsubscribe(g, consume, &consumer_context));
  assert(!inspect(g + 1U).queue_depth);

  // Last record/port progresses independently when the first FIFO is full.
  consumer_generation = s->device.generation;
  s->packet = delivered = allowance = 0;
  assert(usb_midi_rx_subscribe(consumer_generation, consume, &consumer_context));
  for (unsigned int i = 0; i < 5; i++) offer(s, 16);
  source_t *peer = replace(USB_MANAGED_DEVICE_CAPACITY - 1U);
  start(peer);
  for (unsigned int i = 0; i < 5; i++) offer(peer, 16);
  usb_midi_rx_service();
  assert(inspect(consumer_generation).queue_depth == 64 && !delivered &&
      inspect(peer->device.generation).unclaimed_dropped == 64);

  // Malformed transport evidence is terminal; no callback sees its payload.
  for (unsigned int bad = 0; bad < 7; bad++) {
    s = replace(0);
    start(s);
    xhci_bulk_in_info_t *t = offer(s, 1);
    switch (bad) {
      case 0: t->slot_id++; break;
      case 1: t->event_parameter++; break;
      case 2: t->completion_code = 5; break;
      case 3: t->requested = 32; break;
      case 4: t->received = 65; break;
      case 5: t->residual--; break;
      case 6: t->received = 3; t->residual = 61; break;
    }
    usb_midi_rx_service();
    info = inspect(s->device.generation);
    assert(info.state == USB_MIDI_RX_FAILED && !info.events &&
        !info.queue_depth && !info.staged && s->reads == 1);
    assert(!usb_midi_rx_start_auto_generation(s->device.generation));
  }
  s = replace(0);
  start(s);
  xhci_bulk_in_info_t *t = offer(s, 3);
  t->data[0] = 0x00; // Reserved CIN.
  t->data[4] = 0x1b; // Unadvertised cable.
  usb_midi_rx_service();
  info = inspect(s->device.generation);
  assert(info.state == USB_MIDI_RX_RUNNING && info.rejected == 2 &&
      info.unclaimed_dropped == 1);
  s->stream.failed = true;
  usb_midi_rx_service();
  assert(inspect(s->device.generation).state == USB_MIDI_RX_FAILED);
  puts("USB receiver: PASS (actual FIFO/staging, refusal, discard, "
      "replacement, validation)");
  puts("Controller completion, device identity and safe retirement are "
      "modeled; no DMA claim.");
}
