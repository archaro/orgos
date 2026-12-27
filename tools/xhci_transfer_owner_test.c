// Actual endpoint owners with fixed MMIO/cache/DMA completion edges modeled.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xhci_driver.h"
#include "xhci_endpoint_internal.h"
#include "xhci_hw.h"

static xhci_controller_status_t health = {.running=true,.verified=true};
static _Alignas(PAGE_SIZE) uint8_t rings[4][PAGE_SIZE], buffers[4][PAGE_SIZE];
static uint64_t clock_us;
static unsigned int barriers, doorbells, last_barrier, dma_ends;
static bool control_timeout, fail_clean;
static uint8_t control_code = XHCI_COMPLETION_SUCCESS;

const xhci_controller_status_t *xhci_controller_status(void) { return &health; }
uint64_t timer_now_us(void) { return clock_us; }
bool cache_get_info(cache_info_t *c) {
  *c = (cache_info_t){.data_line_size=64,.instruction_line_size=64};return true;
}
bool xhci_cache_get_page_geometry(cache_info_t *c) { return cache_get_info(c); }
bool cache_clean(const void *p, size_t n) { assert(p && n);return !fail_clean; }
bool cache_invalidate(const void *p, size_t n) { assert(p && n);return true; }
bool dma_alloc(uint64_t n, uint64_t a, dma_buffer_t *b) {
  (void)n;(void)a;(void)b;abort(); // All fixture backing is pre-provisioned.
}
bool dma_begin_device(dma_buffer_t *b, dma_direction_t direction) {
  assert(b->pages && b->owner == DMA_OWNER_CPU);
  b->owner = DMA_OWNER_DEVICE;b->direction = direction;return true;
}
bool dma_end_device(dma_buffer_t *b) {
  assert(b->pages && b->owner == DMA_OWNER_DEVICE);
  b->owner = DMA_OWNER_CPU;dma_ends++;return true;
}
bool xhci_probe(xhci_info_t *c) {
  *c = (xhci_info_t){.capability_length=0x20,.max_ports=1,
    .max_slots=8,.doorbell_offset=0x1000};return true;
}
bool xhci_port_read(uint8_t p, xhci_port_t *r) {
  assert(p == 1);
  *r = (xhci_port_t){.number=1,.connected=true,.enabled=true,.powered=true,
    .speed=3};return true;
}
uint32_t xhci_read(uint32_t offset) {
  assert(offset == 0x20 + XHCI_USBSTS);return 0;
}
void xhci_barrier(void) { barriers++; }
void xhci_write(uint32_t offset, uint32_t endpoint) {
  assert(barriers > last_barrier);last_barrier = barriers;doorbells++;
  uint8_t slot = endpoint == 5 ? 1 : 2;
  assert(offset == 0x1000 + 4U * slot);
  xhci_device_t *d = xhci_device_by_slot(slot);
  assert(d);
  if (endpoint == XHCI_BULK_OUT_DCI)
    assert(d->bulk_out.active && d->bulk_out.waiter->active &&
        d->bulk_out.buffer.owner == DMA_OWNER_DEVICE);
  else if (endpoint == XHCI_BULK_IN_DCI)
    assert(d->bulk_in.receiver.state == XHCI_BULK_IN_PENDING &&
        d->bulk_in.receiver.waiter->active &&
        d->bulk_in.buffer.owner == DMA_OWNER_DEVICE);
  else if (endpoint == 1)
    assert(d->ep0.active && d->ep0.completion.waiter->active);
  else {
    assert(endpoint == 5 && d->interrupt.buffer.owner == DMA_OWNER_DEVICE &&
        xhci_completion_slot_busy(1));
  }
}
static void complete(xhci_device_t *d, xhci_event_waiter_t *w,
    uint8_t code, uint32_t residual) {
  xhci_event_t event = {.type=XHCI_TRB_TRANSFER_EVENT,.slot_id=d->slot_id,
    .control=(uint32_t)w->endpoint_id << 16,.parameter=w->trb_address,
    .completion_code=code,.status=((uint32_t)code << 24) | residual};
  xhci_route_target_t target = xhci_completion_target(d);
  assert(xhci_completion_deliver(&event, &target) == XHCI_ROUTE_MATCHED);
}
xhci_dispatch_result_t xhci_dispatch_wait_step(void) {
  xhci_device_t *d = xhci_device_by_slot(2);
  if (control_timeout) { clock_us += XHCI_TRANSFER_TIMEOUT_US;return XHCI_DISPATCH_NONE; }
  assert(d && d->ep0.completion.waiter && d->ep0.active);
  for (unsigned int i = 0; i < 8; i++) buffers[2][i] = 0xa0U + i;
  complete(d, d->ep0.completion.waiter, control_code, 0);
  return XHCI_DISPATCH_OK;
}
static dma_buffer_t buffer(unsigned int index, bool ring) {
  return (dma_buffer_t){.virtual=ring ? rings[index] : buffers[index],
    .physical=0x1000000 + index * 0x1000U,
    .bus=0x100000000ULL + index * 0x1000U + (ring ? 0 : 0x10000U),
    .size=PAGE_SIZE,.pages=1,.owner=ring ? DMA_OWNER_DEVICE : DMA_OWNER_CPU};
}
static xhci_device_t *fresh(void) {
  xhci_device_t *d = xhci_device_at(1);
  // Reset only modeled fixture state; this is not a DMA retirement procedure.
  if (d->bulk_in.receiver.waiter) xhci_waiter_release(d->bulk_in.receiver.waiter);
  if (d->bulk_out.waiter) xhci_waiter_release(d->bulk_out.waiter);
  if (d->ep0.completion.waiter) xhci_waiter_release(d->ep0.completion.waiter);
  assert(!xhci_completion_slot_busy(2));
  memset(rings, 0, sizeof(rings));memset(buffers, 0, sizeof(buffers));
  *xhci_internal_hub() = (xhci_device_t){.slot_id=1,.root_port=1};
  *d = (xhci_device_t){.slot_id=2,.root_port=1,.hub_slot=1,.hub_port=1,
    .speed=1,.prepared=true,.addressed=true,.lifecycle={.slot_requested=true},
    .bulk_in={.ring=buffer(0,true),.buffer=buffer(0,false),.ready=true,.cycle=1},
    .bulk_out={.ring=buffer(1,true),.buffer=buffer(1,false),.ready=true,.cycle=1},
    .ep0={.ring=buffer(2,true),.buffer=buffer(2,false),.cycle=1}};
  clock_us=0;barriers=doorbells=last_barrier=dma_ends=0;
  control_timeout=false;fail_clean=false;control_code=1;
  return d;
}
int main(void) {
  xhci_device_t *d = fresh();
  const uint8_t packet[4] = {0x0b,0xbf,0x66,0x20};
  xhci_bulk_out_async_info_t out;
  // Producer/cycle wrap, completion, ownership transition and explicit reap.
  for (unsigned int i = 0; i < 300; i++) {
    assert(xhci_bulk_out_async_start(2, packet, sizeof(packet)) == XHCI_BULK_OUT_OK);
    assert(!memcmp(d->bulk_out.buffer.virtual, packet, sizeof(packet)));
    assert(!xhci_bulk_out_async_reap(2, &out));
    complete(d, d->bulk_out.waiter, 1, 0);
    xhci_bulk_out_async_service();
    assert(xhci_bulk_out_async_get(2, &out) &&
        out.state == XHCI_BULK_OUT_ASYNC_COMPLETE &&
        d->bulk_out.buffer.owner == DMA_OWNER_CPU);
    assert(xhci_bulk_out_async_reap(2, &out));
  }
  assert(doorbells == 300 && dma_ends == 300 &&
      d->bulk_out.index == 45 && d->bulk_out.cycle == 0);

  d = fresh();
  assert(xhci_bulk_out_async_start(2, packet, 4) == XHCI_BULK_OUT_OK);
  complete(d, d->bulk_out.waiter, 1, 1);
  xhci_bulk_out_async_service();
  assert(xhci_bulk_out_async_get(2, &out) &&
      out.state == XHCI_BULK_OUT_ASYNC_FAILED &&
      out.result == XHCI_BULK_OUT_TRANSFER_FAILED && !dma_ends &&
      d->bulk_out.buffer.owner == DMA_OWNER_DEVICE);
  d = fresh();
  assert(xhci_bulk_out_async_start(2, packet, 4) == XHCI_BULK_OUT_OK);
  clock_us = XHCI_TRANSFER_TIMEOUT_US;
  xhci_bulk_out_async_service();
  assert(xhci_bulk_out_async_get(2, &out) &&
      out.state == XHCI_BULK_OUT_ASYNC_UNCERTAIN &&
      d->bulk_out.waiter->active && !dma_ends);
  assert(!xhci_bulk_out_async_reap(2, &out));
  complete(d, d->bulk_out.waiter, 1, 0);xhci_bulk_out_async_service();
  assert(xhci_bulk_out_async_get(2, &out) &&
      out.state == XHCI_BULK_OUT_ASYNC_FAILED && out.result == XHCI_BULK_OUT_TIMEOUT &&
      dma_ends == 1 && doorbells == 1);

  // The real receive completion FIFO pauses at capacity and rearms on space.
  d = fresh();assert(xhci_bulk_in_stream_start(2) == XHCI_BULK_IN_ARM_OK);
  for (unsigned int i = 0; i < XHCI_BULK_IN_QUEUE_CAPACITY; i++) {
    memset(buffers[0], i, 64);complete(d, d->bulk_in.receiver.waiter, 1, 0);
    xhci_bulk_in_stream_service();
  }
  xhci_bulk_in_stream_stats_t stats;
  assert(xhci_bulk_in_stream_get_stats(2, &stats) && stats.paused &&
      stats.queue_depth == 16 && stats.transfers == 16 && doorbells == 16);
  xhci_bulk_in_info_t in;
  assert(xhci_bulk_in_stream_read(2, &in) && in.data[0] == 0);
  xhci_bulk_in_stream_service();
  assert(doorbells == 17 && xhci_bulk_in_stream_get_stats(2, &stats) &&
      !stats.paused && stats.queue_depth == 15 && stats.transfers == 16);
  for (unsigned int i = 1; i < 16; i++)
    assert(xhci_bulk_in_stream_read(2, &in) && in.data[0] == i);
  // This is the exact hook called after successful synchronous dispatch.
  for (unsigned int i = 16; i < 300; i++) {
    memset(buffers[0], (uint8_t)i, 64);
    complete(d, d->bulk_in.receiver.waiter, 1, 0);
    assert(xhci_bulk_in_service_completed() == 1);
    assert(xhci_bulk_in_stream_read(2, &in) && in.data[0] == (uint8_t)i);
  }
  assert(xhci_bulk_in_stream_get_stats(2, &stats) && stats.transfers == 300 &&
      stats.ring_wraps == 1 && !stats.failed && !stats.queue_depth);

  // A failed Link TRB publication cannot advance or rearm either owner.
  d=fresh();d->bulk_out.wrap_pending=true;d->bulk_out.cycle=0;
  assert(xhci_bulk_out_async_start(2,packet,4)==XHCI_BULK_OUT_OK);
  complete(d,d->bulk_out.waiter,1,0);fail_clean=true;
  xhci_bulk_out_async_service();
  assert(xhci_bulk_out_async_get(2,&out) &&
      out.result==XHCI_BULK_OUT_RING_FAILED &&
      out.state==XHCI_BULK_OUT_ASYNC_FAILED &&
      !d->bulk_out.index && !d->bulk_out.cycle && d->bulk_out.wrap_pending &&
      dma_ends==1 && doorbells==1);
  d=fresh();d->bulk_in.wrap_pending=true;d->bulk_in.cycle=0;
  assert(xhci_bulk_in_stream_start(2)==XHCI_BULK_IN_ARM_OK);
  complete(d,d->bulk_in.receiver.waiter,1,0);fail_clean=true;
  xhci_bulk_in_stream_service();
  assert(xhci_bulk_in_stream_get_stats(2,&stats) && stats.failed &&
      !d->bulk_in.index && !d->bulk_in.cycle && d->bulk_in.wrap_pending &&
      dma_ends==1 && doorbells==1);

  // Control publication, normal completion and retained timeout/late owner.
  d = fresh();
  xhci_setup_packet_t setup = {.request_type=0x80,.request=6,.length=8};
  xhci_control_info_t control;
  assert(xhci_downstream_control_in(2, &setup, &control) == XHCI_CONTROL_OK);
  assert(control.length == 8 && control.data[0] == 0xa0 && control.data[7] == 0xa7 &&
      dma_ends == 1 && !d->ep0.active && !d->ep0.completion.waiter);
  d = fresh();control_timeout = true;
  assert(xhci_downstream_control_in(2, &setup, &control) == XHCI_CONTROL_TIMEOUT);
  assert(d->ep0.failed && d->ep0.completion.uncertain &&
      d->ep0.completion.waiter->active && !dma_ends);
  complete(d, d->ep0.completion.waiter, 1, 0);
  assert(d->ep0.completion.completion_seen && !d->ep0.completion.uncertain &&
      !d->ep0.completion.waiter && d->ep0.failed && !dma_ends);
  assert(xhci_downstream_control_in(2, &setup, &control) == XHCI_CONTROL_NOT_READY);

  // Hub interrupt owner: registered before doorbell, copied once, explicit rearm.
  fresh();xhci_device_t *hub = xhci_internal_hub();
  hub->interrupt = (xhci_interrupt_t){.ring=buffer(3,true),
    .buffer=buffer(3,false),.ready=true,.cycle=1,.mps=1,.dci=5};
  assert(xhci_hub_notify_start() == XHCI_HUB_NOTIFY_OK);
  for (unsigned int completed=0;completed<300;completed++) {
    bool delivered=false;
    for (unsigned int i=0;i<XHCI_EVENT_WAITERS;i++) {
      const xhci_event_waiter_t *w=xhci_completion_at(i);
      if (!w->active || w->slot_id!=1) continue;
      xhci_event_t e={.type=XHCI_TRB_TRANSFER_EVENT,.slot_id=1,
        .control=5U<<16,.parameter=w->trb_address,.completion_code=1};
      xhci_route_target_t target=xhci_completion_target(hub);
      buffers[3][0]=2;
      assert(xhci_completion_deliver(&e,&target)==XHCI_ROUTE_MATCHED);
      delivered=true;break;
    }
    assert(delivered);xhci_hub_notify_service();
    xhci_hub_notify_info_t notification;
    assert(xhci_hub_notify_get_info(&notification) &&
        notification.state==XHCI_HUB_NOTIFY_COMPLETE && notification.changes==2 &&
        notification.notifications==completed+1 && dma_ends==completed+1);
    assert(xhci_hub_notify_resume()==XHCI_HUB_NOTIFY_OK && doorbells==completed+2);
  }
  xhci_hub_notify_info_t notification;
  assert(xhci_hub_notify_get_info(&notification) && notification.ring_wraps==1 &&
      hub->interrupt.index==45 && !hub->interrupt.cycle);
  puts("xHCI transfers: PASS (real OUT/IN wraps, FIFO pause, late owners, EP0 and hub)");
  puts("MMIO/cache/DMA edges modeled; no hardware ordering or delivery claim.");
}
