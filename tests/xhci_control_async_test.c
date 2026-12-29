// Actual EP0 engine and device/completion owners; CPU/cache/DMA edges modeled.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/xhci_control.c"

static xhci_controller_status_t health={.running=true,.verified=true};
static _Alignas(PAGE_SIZE) uint8_t rings[3][PAGE_SIZE], buffers[3][PAGE_SIZE];
static uint64_t now;
static unsigned int reads, doorbells, dispatches, dma_begins, dma_ends;
static bool fail_clean, fail_end;
const xhci_controller_status_t *xhci_controller_status(void) { return &health; }
uint64_t timer_now_us(void) { reads++;return now; }
bool cache_get_info(cache_info_t *c) {
  *c=(cache_info_t){.data_line_size=64,.instruction_line_size=64};return true;
}
bool xhci_cache_get_page_geometry(cache_info_t *c) { return cache_get_info(c); }
bool cache_clean(const void *p,size_t n) { assert(p && n);return !fail_clean; }
bool cache_invalidate(const void *p,size_t n) { assert(p && n);return true; }
bool dma_alloc(uint64_t bytes,uint64_t align,dma_buffer_t *buffer) {
  (void)bytes;(void)align;(void)buffer;abort();
}
bool dma_begin_device(dma_buffer_t *buffer,dma_direction_t direction) {
  assert(buffer->owner==DMA_OWNER_CPU);
  buffer->owner=DMA_OWNER_DEVICE;buffer->direction=direction;dma_begins++;return true;
}
bool dma_end_device(dma_buffer_t *buffer) {
  assert(buffer->owner==DMA_OWNER_DEVICE);
  if (fail_end) return false;
  buffer->owner=DMA_OWNER_CPU;dma_ends++;return true;
}
bool xhci_probe(xhci_info_t *info) {
  *info=(xhci_info_t){.capability_length=0x20,.doorbell_offset=0x1000};return true;
}
bool xhci_port_read(uint8_t port,xhci_port_t *info) {
  assert(port==1);
  *info=(xhci_port_t){.connected=true,.enabled=true,.powered=true,.speed=3};return true;
}
uint32_t xhci_read(uint32_t offset) { assert(offset==0x20+XHCI_USBSTS);return 0; }
void xhci_barrier(void) { }
void xhci_write(uint32_t offset,uint32_t endpoint) {
  assert(endpoint==1 && offset>=0x1004 && offset<=0x100c);
  xhci_device_t *device=xhci_device_by_slot((uint8_t)((offset-0x1000)/4));
  assert(device && device->ep0.active && device->ep0.operation.id &&
      device->ep0.completion.waiter && device->ep0.completion.waiter->active);
  doorbells++;
}
xhci_dispatch_result_t xhci_dispatch_wait_step(void) {
  dispatches++;assert(!"Async EP0 entry points must not dispatch or wait");
  return XHCI_DISPATCH_NONE;
}
static void complete(xhci_device_t *device,uint8_t code) {
  xhci_event_waiter_t *waiter=device->ep0.completion.waiter;
  assert(waiter && waiter->active);
  xhci_event_t event={.type=XHCI_TRB_TRANSFER_EVENT,.slot_id=device->slot_id,
    .control=1U<<16,.parameter=waiter->trb_address,.completion_code=code};
  xhci_route_target_t target=xhci_completion_target(device);
  assert(xhci_completion_deliver(&event,&target)==XHCI_ROUTE_MATCHED);
}
static void fresh(void) {
  // Independent modeled device lifetimes, not an allowed live reset path.
  for (unsigned int i=0;i<XHCI_EVENT_WAITERS;i++)
    xhci_waiter_release((xhci_event_waiter_t *)xhci_completion_at(i));
  memset(rings,0,sizeof(rings));memset(buffers,0,sizeof(buffers));
  for (unsigned int i=0;i<XHCI_MAX_DEVICES;i++)
    *xhci_device_at(i)=(xhci_device_t){0};
  for (unsigned int i=0;i<3;i++) {
    *xhci_device_at(i)=(xhci_device_t){.slot_id=i+1,.root_port=1,
      .hub_slot=i ? 1:0,.hub_port=i,.prepared=true,.addressed=true,
      .lifecycle={.slot_requested=true},.ep0={.cycle=1,
        .ring={.virtual=rings[i],.bus=0x100000000ULL+i*4096,.pages=1,.owner=DMA_OWNER_DEVICE},
        .buffer={.virtual=buffers[i],.bus=0x100010000ULL+i*4096,.pages=1,.owner=DMA_OWNER_CPU}}};
  }
  health=(xhci_controller_status_t){.running=true,.verified=true};
  reads=doorbells=dispatches=dma_begins=dma_ends=0;now=0;
  fail_clean=fail_end=false;
}
static xhci_control_ref_t begin(uint8_t slot,uint16_t bytes) {
  xhci_setup_packet_t setup={.request_type=0x80,.request=6,.length=bytes};
  xhci_control_info_t initial;
  xhci_control_ref_t reference;
  unsigned int before=reads;
  assert(xhci_control_start(slot,&setup,&reference,&initial)==XHCI_CONTROL_OK);
  assert(reference.id && reference.slot_id==slot && initial.slot_id==slot &&
      reads-before==1 && !dispatches);
  memset(&setup,0xa5,sizeof(setup));memset(&initial,0xa5,sizeof(initial));
  return reference;
}
int main(void) {
  xhci_control_async_info_t info;
  xhci_control_ref_t denied;
  xhci_control_info_t initial;
  const xhci_setup_packet_t setup={.request_type=0x80,.request=6,.length=8};
  fresh();xhci_control_ref_t hub=begin(1,8), child=begin(2,8), peer=begin(3,0);
  assert(hub.id!=child.id && child.id!=peer.id);
  for (unsigned int i=0;i<10;i++) {
    unsigned int before=reads;
    assert(xhci_control_poll(child,&info) && info.state==XHCI_CONTROL_PENDING);
    assert(reads-before==1 && !dispatches && doorbells==3 && !dma_ends);
  }
  assert(!xhci_control_reap(child,&info));
  assert(!xhci_control_poll((xhci_control_ref_t){child.id,3},&info) &&
      info.state==XHCI_CONTROL_IDLE);
  assert(xhci_control_start(2,&setup,&denied,&initial)==XHCI_CONTROL_NOT_READY && !denied.id);
  memset(buffers[1],0x7b,8);complete(xhci_device_at(1),1);
  assert(xhci_control_poll(child,&info) && info.state==XHCI_CONTROL_COMPLETE &&
      info.transfer.length==8 && info.transfer.data[7]==0x7b && dma_ends==1);
  memset(buffers[1],0x99,8);
  assert(xhci_control_poll(child,&info) && info.transfer.data[7]==0x7b);
  assert(xhci_control_start(2,&setup,&denied,&initial)==XHCI_CONTROL_NOT_READY);
  assert(xhci_control_reap(child,&info) && !xhci_control_poll(child,&info));
  assert(xhci_control_poll(hub,&info) && info.state==XHCI_CONTROL_PENDING);
  // Quiesce closes admission, while the original completion may still retire.
  assert(xhci_downstream_quiesce(3));complete(xhci_device_at(2),1);
  xhci_control_service();assert(xhci_control_reap(peer,&info) && !info.transfer.length);
  assert(xhci_control_start(3,&setup,&denied,&initial)==XHCI_CONTROL_NOT_READY);
  complete(xhci_device_at(0),1);xhci_control_service();assert(xhci_control_reap(hub,&info));

  // A recycled slot cannot turn the old reference into a replacement owner.
  fresh();xhci_control_ref_t replacement=begin(2,8);
  assert(replacement.id>peer.id && !xhci_control_poll(child,&info));
  complete(xhci_device_at(1),1);assert(xhci_control_reap(replacement,&info)==false);
  xhci_control_service();assert(xhci_control_reap(replacement,&info));
  // No-data and IN TDs exercise exact-boundary and padded EP0 wraps.
  for (unsigned int length=0;length<=8;length+=8) {
    fresh();
    for (unsigned int i=0;i<300;i++) {
      replacement=begin(2,(uint16_t)length);complete(xhci_device_at(1),1);
      xhci_control_service();assert(xhci_control_reap(replacement,&info));
    }
    assert(!dispatches && doorbells==300 && dma_ends==(length ? 300U:0U));
  }
  fresh();child=begin(2,8);now=XHCI_TRANSFER_TIMEOUT_US;xhci_control_service();
  assert(xhci_control_poll(child,&info) && info.state==XHCI_CONTROL_UNCERTAIN &&
      !dispatches && !dma_ends);
  fresh();now=UINT64_MAX-100;child=begin(2,8);now=999899;
  assert(xhci_control_poll(child,&info) && info.state==XHCI_CONTROL_UNCERTAIN &&
      info.transfer.elapsed_us==XHCI_TRANSFER_TIMEOUT_US);
  for (unsigned int code=1;code<=6;code+=5) {
    fresh();child=begin(2,8);xhci_device_t *d=xhci_device_at(1);
    now=XHCI_TRANSFER_TIMEOUT_US;
    assert(xhci_control_poll(child,&info) && info.state==XHCI_CONTROL_UNCERTAIN &&
        info.result==XHCI_CONTROL_TIMEOUT && d->ep0.completion.waiter->active &&
        d->ep0.buffer.owner==DMA_OWNER_DEVICE && !dma_ends);
    assert(!xhci_control_reap(child,&info) && xhci_downstream_quiesce(2));
    complete(d,(uint8_t)code);assert(!d->ep0.completion.waiter);
    assert(xhci_control_poll(child,&info) && info.state==XHCI_CONTROL_TERMINAL_FAILED &&
        info.result==XHCI_CONTROL_TIMEOUT && info.transfer.completion_code==code &&
        !info.transfer.length && !dma_ends && !d->ep0.index && doorbells==1);
    assert(xhci_control_reap(child,&info));
    assert(xhci_control_start(2,&setup,&denied,&initial)==XHCI_CONTROL_NOT_READY);
  }
  fresh();child=begin(2,8);complete(xhci_device_at(1),6);xhci_control_service();
  assert(xhci_control_reap(child,&info) && info.result==XHCI_CONTROL_TRANSFER_FAILED &&
      !dma_ends && xhci_device_at(1)->ep0.buffer.owner==DMA_OWNER_DEVICE);
  fresh();child=begin(2,8);health.dispatch_fault=XHCI_DISPATCH_READ_ERROR;
  assert(xhci_control_poll(child,&info) && info.state==XHCI_CONTROL_UNCERTAIN &&
      info.result==XHCI_CONTROL_EVENT_FAILED && !dma_ends);
  fresh();fail_clean=true;
  assert(xhci_control_start(2,&setup,&denied,&initial)==XHCI_CONTROL_RING_FAILED &&
      !denied.id && !doorbells && dma_begins==1 && dma_ends==1);
  fresh();child=begin(2,8);complete(xhci_device_at(1),1);fail_end=true;
  assert(xhci_control_poll(child,&info) && info.result==XHCI_CONTROL_DMA_FAILED &&
      !info.transfer.length && !dma_ends);
  fresh();xhci_device_at(1)->ep0.index=252;child=begin(2,8);
  complete(xhci_device_at(1),1);fail_clean=true;
  assert(xhci_control_poll(child,&info) && info.result==XHCI_CONTROL_RING_FAILED && dma_ends==1);
  fresh();last_operation=UINT64_MAX;
  assert(xhci_control_start(2,&setup,&denied,&initial)==XHCI_CONTROL_NOT_READY &&
      !denied.id && !doorbells && !dma_begins);
  puts("xHCI EP0: bounded persistent operations, copied data, hub/peer/slot reuse, wraps, retained timeout/late owners and failures PASS");
}
