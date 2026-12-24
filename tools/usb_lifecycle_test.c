// Production lifecycle executor; controller outcomes and device records modeled.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/usb_lifecycle.c"

typedef struct {
  usb_device_t device;
  xhci_downstream_transfer_state_t transfers;
  bool attempted, owned, quiesced, disabled, cleaned;
} fixture_t;
static fixture_t fixtures[USB_HUB_PORTS];
static usb_lifecycle_action_t failing;
static unsigned int calls, last_slot;
static usb_lifecycle_action_t trace[128];
static bool healthy = true;

static fixture_t *slot(uint8_t id) {
  assert(id >= 2 && id < USB_HUB_PORTS + 2U);
  return &fixtures[id - 2U];
}
static bool operation(uint8_t id, usb_lifecycle_action_t action) {
  assert(calls < 128);
  last_slot = id;
  trace[calls++] = action;
  return action != failing;
}
bool usb_service_available(void) { return healthy; }
bool usb_change_get_stats(usb_change_stats_t *s) {
  *s = (usb_change_stats_t){0};return true;
}
bool usb_get_device_at(unsigned int i, usb_device_t *d) {
  if (i >= USB_HUB_PORTS || !fixtures[i].device.generation) return false;
  *d = fixtures[i].device;return true;
}
bool usb_get_device_by_generation(uint32_t g, usb_device_t *d) {
  bool found = false;
  for (unsigned int i = 0; i < USB_HUB_PORTS; i++) {
    if (!g || fixtures[i].device.generation != g) continue;
    if (found) return false;
    *d = fixtures[i].device;found = true;
  }
  return found;
}
bool usb_get_device_by_slot(uint8_t id, usb_device_t *d) {
  bool found = false;
  for (unsigned int i = 0; i < USB_HUB_PORTS; i++) {
    if (!id || fixtures[i].device.slot_id != id) continue;
    if (found) return false;
    *d = fixtures[i].device;found = true;
  }
  return found;
}
bool usb_get_device_by_connection(uint8_t root, uint8_t hub, uint8_t port,
    usb_device_t *d) {
  if (root != 1 || hub != 1 || !port || port > USB_HUB_PORTS) return false;
  *d = fixtures[port - 1U].device;return d->generation != 0;
}
bool usb_get_enumeration_generation(uint32_t g, usb_enum_info_t *e) {
  usb_device_t d;
  if (!usb_get_device_by_generation(g, &d) ||
      !fixtures[d.parent_port - 1U].attempted) return false;
  *e = (usb_enum_info_t){.result=USB_ENUM_OK,.slot_id=d.slot_id};return true;
}
bool xhci_resource_get_info(xhci_resource_info_t *r) {
  *r = (xhci_resource_info_t){.controller_running=healthy};return true;
}
bool xhci_downstream_is_quiesced(uint8_t id) {
  return id && slot(id)->quiesced;
}
bool xhci_downstream_is_slot_disabled(uint8_t id) {
  return id && slot(id)->disabled;
}
bool xhci_downstream_is_cleaned(uint8_t id) {
  return id && slot(id)->cleaned;
}
bool xhci_downstream_connection_ownership(uint8_t r, uint8_t h, uint8_t p,
    xhci_connection_ownership_t *o) {
  assert(r == 1 && h == 1 && p && p <= USB_HUB_PORTS);
  *o = fixtures[p - 1U].owned ? XHCI_CONNECTION_OWNED : XHCI_CONNECTION_UNOWNED;
  return true;
}
bool xhci_downstream_transfer_state(uint8_t id,
    xhci_downstream_transfer_state_t *s) {
  *s = slot(id)->transfers;return true;
}
xhci_in_reconcile_result_t xhci_bulk_in_quiesced_reconcile(uint8_t id) {
  fixture_t *f = slot(id);
  if (!operation(id, USB_LIFECYCLE_RECONCILE_IN)) return XHCI_IN_RECONCILE_FAILED;
  assert(f->transfers.bulk_in_completed);
  f->transfers.bulk_in_pending = false;f->transfers.active_waiters--;
  return XHCI_IN_RECONCILE_RESOLVED;
}
xhci_stop_result_t xhci_downstream_stop_bulk_out(uint8_t id, xhci_stop_info_t *r) {
  fixture_t *f = slot(id);
  *r = (xhci_stop_info_t){.command_result=XHCI_COMMAND_OK,.completion_code=1};
  if (!operation(id, USB_LIFECYCLE_STOP_OUT)) return XHCI_STOP_COMMAND_FAILED;
  assert(f->quiesced && f->transfers.bulk_out_active);
  f->transfers.bulk_out_active = false;f->transfers.active_waiters--;
  return XHCI_STOP_OK;
}
xhci_stop_result_t xhci_downstream_stop_bulk_in(uint8_t id, xhci_stop_info_t *r) {
  fixture_t *f = slot(id);
  *r = (xhci_stop_info_t){.command_result=XHCI_COMMAND_OK,.completion_code=1};
  if (!operation(id, USB_LIFECYCLE_STOP_IN)) return XHCI_STOP_COMMAND_FAILED;
  assert(f->quiesced && f->transfers.bulk_in_pending);
  f->transfers.bulk_in_pending = false;f->transfers.active_waiters--;
  return XHCI_STOP_OK;
}
xhci_disable_result_t xhci_downstream_disable(uint8_t id, xhci_disable_info_t *r) {
  fixture_t *f = slot(id);
  *r = (xhci_disable_info_t){.command_result=XHCI_COMMAND_OK,.completion_code=1};
  if (!operation(id, USB_LIFECYCLE_DISABLE)) return XHCI_DISABLE_COMMAND_FAILED;
  assert(f->quiesced && !f->transfers.active_waiters);
  f->disabled = true;return XHCI_DISABLE_OK;
}
xhci_bulk_in_retire_result_t xhci_bulk_in_stream_retire(uint8_t id) {
  fixture_t *f = slot(id);
  if (!operation(id, USB_LIFECYCLE_RETIRE_IN)) return XHCI_BULK_IN_RETIRE_BUSY;
  assert(f->disabled && f->transfers.bulk_in_started);
  f->transfers.bulk_in_started = false;return XHCI_BULK_IN_RETIRE_OK;
}
xhci_cleanup_result_t xhci_downstream_cleanup(uint8_t id, xhci_cleanup_info_t *r) {
  fixture_t *f = slot(id);*r = (xhci_cleanup_info_t){0};
  if (!operation(id, USB_LIFECYCLE_CLEANUP)) return XHCI_CLEANUP_DMA_FAILED;
  assert(f->disabled && !f->transfers.bulk_in_started);
  f->cleaned = true;return XHCI_CLEANUP_OK;
}
bool usb_device_finalize_disconnect_generation(uint32_t g, uint8_t id) {
  fixture_t *f = slot(id);
  if (!operation(id, USB_LIFECYCLE_DETACH)) return false;
  assert(f->cleaned && f->device.generation == g && f->device.slot_id == id);
  f->device.slot_id = 0;f->device.state = USB_DEVICE_DETACHED;return true;
}
xhci_recycle_result_t xhci_downstream_recycle(uint8_t id) {
  fixture_t *f = slot(id);
  if (!operation(id, USB_LIFECYCLE_RECYCLE)) return XHCI_RECYCLE_BUSY;
  assert(f->cleaned && !f->device.slot_id && f->owned);
  f->owned = false;return XHCI_RECYCLE_OK;
}
bool usb_enumeration_rearm_generation(uint32_t g) {
  usb_device_t d;assert(usb_get_device_by_generation(g, &d));
  fixture_t *f = &fixtures[d.parent_port - 1U];
  if (!operation(d.parent_port + 1U, USB_LIFECYCLE_REARM)) return false;
  assert(!f->owned && !f->device.slot_id && f->attempted);
  f->attempted = false;return true;
}
static void fresh(unsigned int count) {
  memset(fixtures, 0, sizeof(fixtures));
  lifecycle_scheduler = (usb_lifecycle_scheduler_t){0};
  calls = 0;failing = USB_LIFECYCLE_IDLE;healthy = true;
  for (unsigned int i = 0; i < count; i++) {
    fixtures[i] = (fixture_t){.device={.root_port=1,.parent_slot=1,
      .parent_port=i+1,.slot_id=i+2,.generation=i+10,
      .state=USB_DEVICE_DISCONNECTING},.attempted=true,.owned=true,.quiesced=true,
      .transfers={.bulk_in_started=true,.bulk_in_pending=true,.active_waiters=1,
        .endpoint_states_valid=true,.bulk_in_ep_state=1,.bulk_out_ep_state=1}};
  }
}
static usb_lifecycle_run_info_t run(uint32_t g) {
  usb_lifecycle_run_info_t r;
  assert(usb_lifecycle_get_run_info_generation(g, &r));return r;
}
int main(void) {
  fresh(USB_HUB_PORTS);
  assert(!usb_lifecycle_arm_generation(0));
  usb_lifecycle_auto_arm();
  assert(run(10).state == USB_LIFECYCLE_RUN_ARMED);
  usb_lifecycle_run_info_t absent;
  assert(!usb_lifecycle_get_run_info_generation(11, &absent));
  for (unsigned int i = 1; i < USB_HUB_PORTS; i++)
    assert(usb_lifecycle_arm_generation(i + 10));
  assert(!usb_lifecycle_arm_generation(10) && usb_lifecycle_blocks_enumeration());
  const usb_lifecycle_action_t expected[] = {USB_LIFECYCLE_STOP_IN,
    USB_LIFECYCLE_DISABLE,USB_LIFECYCLE_RETIRE_IN,USB_LIFECYCLE_CLEANUP,
    USB_LIFECYCLE_DETACH,USB_LIFECYCLE_RECYCLE,USB_LIFECYCLE_REARM};
  for (unsigned int step = 0; step < sizeof(expected)/sizeof(expected[0]); step++) {
    for (unsigned int i = 0; i < USB_HUB_PORTS; i++) {
      unsigned int before = calls;
      uint32_t retired = usb_lifecycle_service();
      assert(calls == before + 1 && last_slot == i + 2 &&
          trace[calls - 1U] == expected[step]);
      assert(retired == (expected[step] == USB_LIFECYCLE_REARM ? i + 10 : 0));
    }
  }
  assert(!usb_lifecycle_blocks_enumeration());
  for (unsigned int i = 0; i < USB_HUB_PORTS; i++)
    assert(run(i + 10).state == USB_LIFECYCLE_RUN_COMPLETE);
  usb_lifecycle_fail(USB_LIFECYCLE_FAULT_ROOT_PORT);
  assert(run(10).state == USB_LIFECYCLE_RUN_COMPLETE);

  // Inject each operation failure, retain evidence and prohibit retry/reuse.
  for (failing = USB_LIFECYCLE_RECONCILE_IN;
       failing <= USB_LIFECYCLE_REARM; failing++) {
    usb_lifecycle_action_t fail = failing;
    fresh(2);failing = fail;
    if (fail == USB_LIFECYCLE_RECONCILE_IN)
      fixtures[0].transfers.bulk_in_completed = true;
    if (fail == USB_LIFECYCLE_STOP_OUT) {
      fixtures[0].transfers.bulk_out_active = true;
      fixtures[0].transfers.bulk_out_waiter_pending = true;
      fixtures[0].transfers.active_waiters++;
    }
    fixture_t peer = fixtures[1];
    assert(usb_lifecycle_arm_generation(10));
    for (unsigned int step = 0; step < 10 &&
         run(10).state == USB_LIFECYCLE_RUN_ARMED; step++) {
      unsigned int before = calls;assert(!usb_lifecycle_service());
      assert(calls <= before + 1);
    }
    usb_lifecycle_run_info_t r = run(10);
    assert(r.state == USB_LIFECYCLE_RUN_FAILED && r.slot_id == 2 &&
        r.last_action == fail && !r.last_succeeded &&
        r.fault == USB_LIFECYCLE_FAULT_OPERATION &&
        usb_lifecycle_blocks_enumeration());
    unsigned int before = calls;
    assert(!usb_lifecycle_service() && calls == before);
    assert(!memcmp(&peer, &fixtures[1], sizeof(peer)));
    assert(!usb_lifecycle_arm_generation(10));
  }
  fresh(1);assert(usb_lifecycle_arm_generation(10));
  fixtures[0].device.slot_id = 3;
  assert(!usb_lifecycle_service() && !calls &&
      run(10).fault == USB_LIFECYCLE_FAULT_BLOCKED && run(10).slot_id == 2);
  fresh(1);assert(usb_lifecycle_arm_generation(10));
  healthy = false;usb_lifecycle_fail(USB_LIFECYCLE_FAULT_XHCI_SERVICE);
  assert(!usb_lifecycle_service() && !calls &&
      run(10).fault == USB_LIFECYCLE_FAULT_XHCI_SERVICE);
  assert(usb_lifecycle_fault_selftest() && usb_lifecycle_disable_fault_selftest());
  puts("USB lifecycle: PASS (real executor, 4 owners, retained slots, all operation failures)");
  puts("Controller completion and DMA retirement modeled; no hardware claim.");
}
