// Fixed failed-discovery procedure through the actual enumeration engine.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/usb_enumerate.c"
static unsigned int reads;
static xhci_connection_ownership_t ownership=XHCI_CONNECTION_UNOWNED;
bool usb_get_init_info(usb_init_info_t *i) {
  *i=(usb_init_info_t){.result=USB_INIT_OK,.root_port=1,.slot_id=1};return true;
}
uint32_t usb_auto_enum_port_request_epoch(uint8_t p) { assert(p==1);return 7; }
usb_hub_result_t usb_hub_port_status(uint8_t p,usb_hub_port_t *s) {
  assert(p==1);reads++;*s=(usb_hub_port_t){.port=p,.status=0x100};return USB_HUB_OK;
}
bool xhci_downstream_connection_ownership(uint8_t r,uint8_t h,uint8_t p,
    xhci_connection_ownership_t *o) {
  assert(r==1 && h==1 && p==1);*o=ownership;return true;
}
void usb_auto_enum_attempt_recorded(uint8_t p,uint32_t epoch) {
  assert(p==1 && epoch==7);
}
int main(void) {
  usb_init_info_t root={.root_port=1,.slot_id=1};
  usb_enum_info_t i;
  uint64_t old,current;
  for(unsigned int n=1;n<=3;n++) {
    assert(usb_enumerate_record(&managed_devices[0],&root,1,4,&i)==
        USB_ENUM_DEVICE_NOT_FOUND);
    assert(i.stage==USB_ENUM_STAGE_DISCOVER && !i.slot_attempted);
    assert(usb_managed_record_identity(0,&current) && current==n);
    assert(managed_devices[0].device.generation==0 && device_generation==0);
    old=current;
    unsigned int before=reads;
    assert(usb_enumerate_record(&managed_devices[0],&root,1,4,&i)==
        USB_ENUM_ALREADY_ATTEMPTED);
    assert(reads==before && usb_managed_record_identity(0,&current) && current==old);
    ownership=XHCI_CONNECTION_UNCERTAIN;
    assert(!usb_enumeration_rearm_rejected(1));
    assert(usb_managed_record_identity(0,&current) && current==old);
    ownership=XHCI_CONNECTION_UNOWNED;
    assert(usb_enumeration_rearm_rejected(1));
    assert(!usb_managed_record_identity(0,&current) && !current);
  }
  record_incarnation=UINT64_MAX;
  usb_managed_device_t before=managed_devices[0];
  unsigned int count=reads;
  assert(usb_enumerate_record(&managed_devices[0],&root,1,4,&i)==USB_ENUM_NOT_READY);
  assert(!memcmp(&before,&managed_devices[0],sizeof(before)) && reads==count);
  puts("USB records: PASS (pre-generation failure, reuse, stable identity, uncertainty, exhaustion)");
}

usb_hub_result_t usb_hub_port_debounce(uint8_t port, usb_hub_port_t *result) {
  (void)port;
  (void)result;
  abort(); // This failed-discovery fixture must never issue hardware work.
}

usb_hub_result_t usb_hub_port_reset(
    uint8_t port, usb_hub_reset_info_t *result) {
  (void)port;
  (void)result;
  abort(); // This failed-discovery fixture must never issue hardware work.
}

bool usb_midi_parse_config(const uint8_t *data,
    unsigned int length, usb_midi_config_t *result) {
  (void)data;
  (void)length;
  (void)result;
  abort(); // This failed-discovery fixture must never issue hardware work.
}

bool usb_midi_quirks_apply(uint8_t slot_id,
    uint32_t quirks, uint32_t *detail) {
  (void)slot_id;
  (void)quirks;
  (void)detail;
  abort(); // This failed-discovery fixture must never issue hardware work.
}

uint32_t usb_midi_quirks_lookup(uint16_t vendor_id,uint16_t product_id) {
  (void)vendor_id;
  (void)product_id;
  abort(); // This failed-discovery fixture must never issue hardware work.
}

xhci_address_result_t xhci_address_downstream(
    uint8_t slot_id, xhci_address_info_t *result) {
  (void)slot_id;
  (void)result;
  abort(); // This failed-discovery fixture must never issue hardware work.
}

xhci_bulk_config_result_t xhci_downstream_bulk_configure(
    uint8_t slot_id, uint8_t in_address, uint16_t in_mps,
    uint8_t out_address, uint16_t out_mps, xhci_bulk_config_info_t *result) {
  (void)slot_id;
  (void)in_address;
  (void)in_mps;
  (void)out_address;
  (void)out_mps;
  (void)result;
  abort(); // This failed-discovery fixture must never issue hardware work.
}

xhci_control_result_t xhci_downstream_control_in(uint8_t slot_id,
    const xhci_setup_packet_t *setup, xhci_control_info_t *result) {
  (void)slot_id;
  (void)setup;
  (void)result;
  abort(); // This failed-discovery fixture must never issue hardware work.
}

xhci_control_result_t xhci_downstream_control_no_data(uint8_t slot_id,
    const xhci_setup_packet_t *setup, xhci_control_info_t *result) {
  (void)slot_id;
  (void)setup;
  (void)result;
  abort(); // This failed-discovery fixture must never issue hardware work.
}

xhci_ep0_update_result_t xhci_downstream_ep0_update(uint8_t slot_id,
    uint16_t max_packet_size, xhci_ep0_update_info_t *result) {
  (void)slot_id;
  (void)max_packet_size;
  (void)result;
  abort(); // This failed-discovery fixture must never issue hardware work.
}

xhci_device_result_t xhci_downstream_prepare(
    uint8_t hub_port, uint8_t speed, xhci_device_info_t *result) {
  (void)hub_port;
  (void)speed;
  (void)result;
  abort(); // This failed-discovery fixture must never issue hardware work.
}

xhci_slot_result_t xhci_enable_downstream_slot(uint8_t hub_port,
    xhci_slot_info_t *result) {
  (void)hub_port;
  (void)result;
  abort(); // This failed-discovery fixture must never issue hardware work.
}
