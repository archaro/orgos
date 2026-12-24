// Actual completion ownership core. No controller, cache or DMA simulation.
#include <assert.h>
#include <stdio.h>
#include "xhci_completion.h"
#include "page.h"

static xhci_event_t event(uint8_t slot, uint8_t endpoint, uint64_t address,
    uint8_t code) {
  return (xhci_event_t){.type=XHCI_TRB_TRANSFER_EVENT,.slot_id=slot,
    .control=(uint32_t)endpoint << 16,.parameter=address,.completion_code=code};
}
int main(void) {
  assert(!xhci_completion_at(XHCI_EVENT_WAITERS));
  assert(!xhci_completion_register(0, 0, 0, 0x1000));
  assert(!xhci_completion_register(XHCI_TRB_COMMAND_EVENT, 1, 0, 0x1000));
  assert(!xhci_completion_register(XHCI_TRB_TRANSFER_EVENT, 0, 3, 0x1000));
  assert(!xhci_completion_register(XHCI_TRB_COMMAND_EVENT, 0, 0, 0));
  xhci_completion_stats_t stats;
  xhci_completion_get_stats(&stats);
  assert(stats.invalid_rejections == 4 && !stats.high_water);
  xhci_event_waiter_t *owners[XHCI_EVENT_WAITERS];
  for (unsigned int i = 0; i < XHCI_EVENT_WAITERS - 1U; i++) {
    owners[i] = xhci_completion_register(XHCI_TRB_TRANSFER_EVENT, 2, 3,
        0x1000 + 16U * i);
    assert(owners[i]);
  }
  assert(!xhci_completion_register(XHCI_TRB_TRANSFER_EVENT, 2, 3, 0x1000));
  assert(!xhci_completion_register(XHCI_TRB_TRANSFER_EVENT, 2, 3, 0x2000));
  owners[7] = xhci_completion_register(XHCI_TRB_COMMAND_EVENT, 0, 0, 0x3000);
  assert(owners[7]);
  assert(!xhci_completion_register(XHCI_TRB_COMMAND_EVENT, 0, 0, 0x4000));
  xhci_completion_get_stats(&stats);
  assert(stats.high_water == 8 && stats.duplicate_rejections == 1 &&
      stats.capacity_rejections == 2 && xhci_completion_slot_busy(2) &&
      !xhci_completion_slot_busy(3));
  xhci_event_t e = {.type=XHCI_TRB_COMMAND_EVENT,.slot_id=5,
    .parameter=0x3000,.completion_code=1};
  assert(xhci_completion_deliver(&e, NULL) == XHCI_ROUTE_MATCHED);
  assert(owners[7]->completed && owners[7]->event.slot_id == 5);
  assert(xhci_completion_deliver(&e, NULL) == XHCI_ROUTE_DUPLICATE);
  xhci_waiter_release(owners[7]);
  for (unsigned int i = 0; i < 7; i++) {
    e = event(3, 3, owners[i]->trb_address, 1);
    assert(xhci_completion_deliver(&e, NULL) == XHCI_ROUTE_UNMATCHED &&
        !owners[i]->completed);
    e.slot_id = 2;e.control = 4U << 16;
    assert(xhci_completion_deliver(&e, NULL) == XHCI_ROUTE_UNMATCHED);
    e.control = 3U << 16;
    assert(xhci_completion_deliver(&e, NULL) == XHCI_ROUTE_MATCHED &&
        owners[i]->completed);
    assert(xhci_completion_deliver(&e, NULL) == XHCI_ROUTE_DUPLICATE);
    xhci_waiter_release(owners[i]);
  }
  assert(!xhci_completion_slot_busy(2));

  // Timeout retains the exact EP0 owner. A definitive late success or error
  // resolves ownership once without restoring the failed caller operation.
  for (unsigned int code = 1; code <= 6; code += 5) {
    xhci_event_waiter_t *w = xhci_completion_register(
        XHCI_TRB_TRANSFER_EVENT, 2, 1, 0x1020);
    assert(w);w->td_start = 0x1000;
    xhci_ep0_completion_t ep0 = {.submitted=true,.uncertain=true,.waiter=w};
    xhci_route_target_t target = {.slot_id=2,.ep0=&ep0};
    assert(!xhci_ep0_late_reconcile(&ep0, w) && w->active &&
        !w->completed && ep0.uncertain);
    e = event(3, 1, 0x1020, code);
    assert(xhci_completion_deliver(&e, &target) == XHCI_ROUTE_INVALID &&
        ep0.waiter == w && w->active);
    e.slot_id = 2;
    if (code != 1) e.parameter = 0x1000; // Setup-stage error.
    assert(xhci_completion_deliver(&e, &target) == XHCI_ROUTE_MATCHED);
    assert(ep0.submitted && ep0.completion_seen && !ep0.uncertain &&
        ep0.completion_code == code && ep0.late_completions == 1 &&
        !ep0.waiter && !w->active && !xhci_completion_slot_busy(2));
    assert(!xhci_ep0_late_reconcile(&ep0, w));
  }

  // Stop Endpoint can identify a dequeue position within the original ring.
  // It does not implicitly complete/release an unrelated pending TD.
  const uint64_t ring = 0x100001000ULL;
  xhci_event_waiter_t *w = xhci_completion_register(
      XHCI_TRB_TRANSFER_EVENT, 2, XHCI_BULK_OUT_DCI, ring + 16);
  assert(w);
  xhci_stop_event_state_t stop = {.armed=true,.slot_id=2,
    .endpoint_id=XHCI_BULK_OUT_DCI};
  xhci_route_target_t target = {.slot_id=2,.stop_out=&stop,
    .out_ring={.bus=ring,.pages=1}};
  e = event(2, XHCI_BULK_OUT_DCI, ring - 16, XHCI_COMPLETION_STOPPED);
  assert(xhci_completion_deliver(&e, &target) == XHCI_ROUTE_INVALID);
  e.parameter = ring + PAGE_SIZE;
  assert(xhci_completion_deliver(&e, &target) == XHCI_ROUTE_INVALID);
  e.parameter = ring + 1;
  assert(xhci_completion_deliver(&e, &target) == XHCI_ROUTE_INVALID &&
      !stop.received && !w->completed);
  e.parameter = ring + 32;
  assert(xhci_completion_deliver(&e, &target) == XHCI_ROUTE_STOPPED &&
      stop.received && w->active && !w->completed &&
      stop.trb_address == ring + 32);
  assert(xhci_completion_deliver(&e, &target) == XHCI_ROUTE_UNMATCHED);
  stop.received = false;e.parameter = w->trb_address;
  assert(xhci_completion_deliver(&e, &target) == XHCI_ROUTE_MATCHED &&
      stop.received && w->active && w->completed);
  xhci_waiter_release(w);
  assert(xhci_ep0_match_selftest() && xhci_ep0_late_selftest());
  puts("xHCI completion: PASS (actual pool, reserve, duplicates, routing, late EP0, stopped events)");
  puts("No MMIO/cache/DMA calls; hardware event acquisition remains target-only.");
}
