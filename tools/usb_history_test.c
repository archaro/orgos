// Exercise actual history, compatibility counters and notification validity.
#include <assert.h>
#include <stdio.h>
#include "../src/usb.c"

static unsigned int notifications, hub_reads;
static usb_device_t device = {.generation=7, .root_port=1,
  .parent_slot=1, .parent_port=1, .state=USB_DEVICE_DETACHED};

uint64_t timer_now_us(void) { return 123456 + notifications; }
void usb_device_port_changed(uint8_t p, uint16_t s, uint16_t c) {
  assert(p && p <= USB_HUB_PORTS && s == 1 && c == 1);
  assert(last_port_change[p].valid);
  notifications++;
}
bool usb_get_device_by_generation(uint32_t g, usb_device_t *out) {
  if (g != device.generation) return false;
  *out = device;
  return true;
}
bool usb_get_device_by_connection(uint8_t r, uint8_t h, uint8_t p,
    usb_device_t *out) {
  if (r != device.root_port || h != device.parent_slot ||
      p != device.parent_port) return false;
  *out = device;
  return true;
}
usb_hub_result_t usb_hub_port_status(uint8_t p, usb_hub_port_t *out) {
  assert(p && p <= USB_HUB_PORTS);
  hub_reads++;
  *out = (usb_hub_port_t){.port=p, .status=0x101};
  return USB_HUB_OK;
}

int main(void) {
  usb_history_info_t info;
  usb_history_record_t a, b;
  usb_change_stats_t stats;
  usb_hub_port_t port = {.status=1, .change=1};
  usb_history_get_info(&info);
  assert(!info.retained && !info.oldest && !info.latest);
  assert(usb_history_inspect(1, &a) == USB_HISTORY_FUTURE);
  assert(!usb_cached_hub_port_get(1, &a));
  for (unsigned int i = 1; i <= 40; i++) {
    usb_change_enqueue(1, &port);
    usb_history_get_info(&info);
    assert(info.latest == i && info.retained == (i < 16 ? i : 16));
    assert(info.oldest == (i > 16 ? i - 15 : 1));
    assert(info.displaced == (i > 16 ? i - 16 : 0));
    assert(usb_history_inspect(i, &a) == USB_HISTORY_PRESENT);
    assert(usb_history_inspect(i, &b) == USB_HISTORY_PRESENT);
    assert(a.sequence == b.sequence && a.port == 1 && a.status == 1 &&
        a.change == 1 && a.observed_us == 123455 + i && a.epoch == i);
    assert(usb_change_get_stats(&stats));
    assert(stats.recorded == i && stats.consumed == 0 &&
        stats.queued == info.retained && stats.dropped == info.displaced);
    assert(usb_cached_hub_port_get(1, &b) && b.sequence == a.sequence &&
        b.epoch == a.epoch && b.observed_us == a.observed_us);
    assert(usb_history_inspect(i + 1, &b) == USB_HISTORY_FUTURE);
    if (i > 16)
      assert(usb_history_inspect(i - 16, &b) == USB_HISTORY_LOST);
  }
  // A frozen traversal terminates while every lookup produces more history.
  uint64_t bound = info.latest, sequence = info.oldest;
  unsigned int steps = 0;
  for (; sequence <= bound; sequence++, steps++) {
    usb_change_enqueue(1, &port);
    assert(usb_history_inspect(sequence, &a) == USB_HISTORY_LOST);
  }
  assert(steps == 16 && notifications == 56);

  // The wrapping compatibility counter must never mean "no notification".
  change_stats.recorded = UINT32_MAX - 1U;
  usb_change_enqueue(1, &port);
  usb_lifecycle_port_info_t lifecycle;
  assert(usb_lifecycle_port_inspect_generation(7, &lifecycle) &&
      lifecycle.notification_seen && lifecycle.last_sequence == UINT32_MAX);
  usb_change_enqueue(1, &port);
  assert(usb_change_get_stats(&stats) && stats.recorded == 0 &&
      stats.consumed == 0 && stats.queued == 16 && stats.dropped == 42);
  assert(usb_lifecycle_port_inspect_generation(7, &lifecycle) &&
      lifecycle.notification_seen && lifecycle.last_sequence == 0 &&
      lifecycle.last_status == 1 && lifecycle.last_change == 1);
  uint32_t epoch = usb_connection_epoch(1);
  usb_auto_enum_attempt_recorded(1, epoch);
  assert(!(auto_enum_scheduler.pending_ports & (1U << 1)));
  usb_auto_enum_reconsider_retired(7);
  assert((auto_enum_scheduler.pending_ports & (1U << 1)) &&
      usb_connection_epoch(1) == epoch);
  assert(usb_cached_hub_port_get(1, &a) && a.sequence == 58);

  // Exercise the last supported port, plus invalid cache/lifecycle indices.
  usb_change_enqueue(USB_HUB_PORTS, &port);
  assert(usb_cached_hub_port_get(USB_HUB_PORTS, &a) &&
      a.port == USB_HUB_PORTS && a.sequence == 59 && a.epoch == 1);
  assert(!usb_cached_hub_port_get(0, &a));
  assert(!usb_cached_hub_port_get(USB_HUB_PORTS + 1U, &a));
  assert(!usb_cached_hub_port_get(UINT8_MAX, &a));
  unsigned int before = hub_reads;
  device.parent_port = USB_HUB_PORTS + 1U;
  assert(!usb_lifecycle_port_inspect_generation(7, &lifecycle));
  device.parent_port = 16;
  assert(!usb_lifecycle_port_inspect_generation(7, &lifecycle));
  assert(hub_reads == before);
  device.parent_port = 1;

  // Full-width history exhaustion retains operational validity/accounting.
  history_serial = UINT64_MAX - 1U;
  usb_change_enqueue(1, &port);
  assert(usb_history_inspect(UINT64_MAX, &a) == USB_HISTORY_PRESENT);
  assert(usb_cached_hub_port_get(1, &a) && a.sequence == UINT64_MAX);
  usb_change_enqueue(1, &port);
  usb_history_get_info(&info);
  assert(info.exhausted && !info.retained && info.latest == UINT64_MAX);
  assert(usb_history_inspect(UINT64_MAX, &a) == USB_HISTORY_LOST);
  assert(!usb_cached_hub_port_get(1, &a));
  assert(usb_cached_hub_port_get(USB_HUB_PORTS, &a) && a.sequence == 59);
  assert(usb_lifecycle_port_inspect_generation(7, &lifecycle) &&
      lifecycle.notification_seen && lifecycle.last_sequence == 3);
  assert(usb_change_get_stats(&stats) && stats.recorded == 3 &&
      stats.consumed == 0 && stats.queued == 16 && stats.dropped == 45);
  assert(notifications == 61);
  puts("USB history: PASS (retention, two observers, counters, wrap, bounds, "
      "exhaustion)");
}
