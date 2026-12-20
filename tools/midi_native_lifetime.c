// Fixed USB completion model supporting real native SysEx/context cleanup.
#include <assert.h>
#include <string.h>
#include "midi_ports.h"
#include "midi_ports_internal.h"
#include "usb_enumerate.h"
#include "usb_midi_rx.h"
#include "xhci_dma_diag.h"
#include "../src/midi_output.c"

static xhci_bulk_out_async_info_t hardware;
static unsigned int eox_packets;
static usb_device_t device(void) {
  return (usb_device_t){.generation=55,.slot_id=1,.root_port=1,.parent_slot=1,
    .parent_port=1,.vendor_id=0x1234,.product_id=0x5678,.state=USB_DEVICE_ACTIVE};
}
bool usb_get_device_at(unsigned int n,usb_device_t *d) {*d=device();return n==0;}
bool usb_get_device_by_generation(uint32_t g,usb_device_t *d) {*d=device();return g==55;}
bool usb_get_device_by_slot(uint8_t s,usb_device_t *d) {*d=device();return s==1;}
bool usb_get_device_by_connection(uint8_t r,uint8_t h,uint8_t p,usb_device_t *d) {
  *d=device();return r==1 && h==1 && p==1;
}
bool usb_managed_record_identity(unsigned int n,uint64_t *i) {*i=1;return n==0;}
bool usb_get_enumeration_generation(uint32_t g,usb_enum_info_t *i) {
  *i=(usb_enum_info_t){.result=USB_ENUM_OK,.slot_id=1,.hub_port=1,
    .vendor_id=0x1234,.product_id=0x5678,
    .midi={.midi_found=true,.out_found=true,.bulk_out_jacks=1}};return g==55;
}
bool xhci_dma_diag_owned(uint8_t s) {(void)s;return false;}
bool xhci_bulk_out_async_get(uint8_t s,xhci_bulk_out_async_info_t *i) {
  assert(s==1);*i=hardware;return true;
}
xhci_bulk_out_result_t xhci_bulk_out_async_start(uint8_t s,const uint8_t *data,uint32_t size) {
  assert(s==1 && hardware.state==XHCI_BULK_OUT_ASYNC_IDLE);
  for (unsigned int n=0;n<size;n+=4)
    if ((data[n]&15)==5 && data[n+1]==0xf7) eox_packets++;
  hardware=(xhci_bulk_out_async_info_t){.state=XHCI_BULK_OUT_ASYNC_COMPLETE,
    .result=XHCI_BULK_OUT_OK,.transfer={.length=size}};
  return XHCI_BULK_OUT_OK;
}
bool xhci_bulk_out_async_reap(uint8_t s,xhci_bulk_out_async_info_t *i) {
  assert(s==1);
  if (hardware.state!=XHCI_BULK_OUT_ASYNC_COMPLETE) return false;
  *i=hardware;hardware=(xhci_bulk_out_async_info_t){0};return true;
}
extern void midi_native_advance_time(void);
static void progress(void) {midi_native_advance_time();midi_output_service();}
void midi_native_lifetime_prepare(void) {
  for (unsigned int n=0;n<16;n++) progress();
  midi_port_info_t d;
  if (!midi_ports_get(1,&d)) {
    midi_port_key_t key={.root_port=1,.hub_port=1,.vendor_id=0x1234,
      .product_id=0x5678,.cable=0,.direction=MIDI_PORT_OUT};
    assert(midi_ports_define(1,&key));
  }
  midi_port_device_t dvc={.generation=55,.slot_id=1,.root_port=1,.hub_port=1,
    .vendor_id=0x1234,.product_id=0x5678,.out_cables=1};
  assert(midi_ports_reconcile(&dvc,1));midi_port_io_service();
  assert(!outputs[0].info.queue_depth && !outputs[0].info.sysex_active);
  eox_packets=0;
}
void midi_native_lifetime_progress(void) {
  assert(outputs[0].info.sysex_active && outputs[0].info.queue_depth==64);
  progress();progress(); // Real output service reaps a modeled completed batch.
  assert(outputs[0].info.queue_depth<64 && !eox_packets);
}
void midi_native_lifetime_check(void) {
  assert(!outputs[0].info.sysex_active && outputs[0].info.queue_depth);
  for (unsigned int n=0;n<16;n++) progress();
  assert(!outputs[0].info.queue_depth && eox_packets==1);
}

// Input startup is not part of this output-session lifetime procedure.
// Keep native MIDI code linked; any accidental IN acquisition fails closed.
bool usb_midi_rx_get_info(uint32_t g,usb_midi_rx_info_t *i) {
  (void)g;*i=(usb_midi_rx_info_t){0};return false;
}
bool usb_midi_rx_start_auto_generation(uint32_t g) {(void)g;return false;}
bool usb_midi_rx_subscribe(uint32_t g,usb_midi_rx_consumer_t c,void *p) {
  (void)g;(void)c;(void)p;return false;
}
bool usb_midi_rx_unsubscribe(uint32_t g,usb_midi_rx_consumer_t c,void *p) {
  (void)g;(void)c;(void)p;return false;
}
