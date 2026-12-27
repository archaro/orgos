// Real hub-reset coordination with a timed control-transport model.
#include <assert.h>
#include <stdio.h>
#include "usb.h"
#include "usb_hub.h"

static uint64_t now, began, read_us, ready_us;
static unsigned int polls, acknowledgements, recoveries;
static bool reset, hold, changes_published, disconnected, overcurrent, fail;
static uint16_t changes;
uint64_t timer_now_us(void) { return now; }
void timer_delay_ms(uint32_t ms) {
  assert(ms==1 || ms==50);
  if (ms==50) recoveries++;
  now+=(uint64_t)ms*1000;
}
bool usb_get_init_info(usb_init_info_t *info) {
  *info=(usb_init_info_t){.result=USB_INIT_OK,.address=1,.slot_id=1,.root_port=1};
  return true;
}
xhci_control_result_t xhci_control_in(const xhci_setup_packet_t *s,
    xhci_control_info_t *r) {
  assert(s->request_type==0xa3 && !s->request && s->index==1 && s->length==4);
  now+=read_us;
  *r=(xhci_control_info_t){.completion_code=1,.length=4};
  uint16_t status=0x101; // Connected and powered.
  if (reset) {
    polls++;
    if (fail) return XHCI_CONTROL_TIMEOUT;
    if (disconnected) status=0x100;
    else if (overcurrent) status|=8;
    else if (hold || now-began<ready_us) status|=16;
    else {
      status|=0x402; // High speed, enabled, reset no longer asserted.
      if (!changes_published) { changes=0x13;changes_published=true; }
    }
  }
  r->data[0]=(uint8_t)status;r->data[1]=(uint8_t)(status>>8);
  r->data[2]=(uint8_t)changes;r->data[3]=(uint8_t)(changes>>8);
  return XHCI_CONTROL_OK;
}
xhci_control_result_t xhci_control_no_data(const xhci_setup_packet_t *s,
    xhci_control_info_t *r) {
  assert(s->request_type==0x23 && s->index==1 && !s->length);
  *r=(xhci_control_info_t){.completion_code=1};
  if (s->request==3) {
    assert(s->value==4 && !reset);
    reset=true;began=now;
  } else {
    assert(s->request==1 && (s->value==16 || s->value==17 || s->value==20));
    changes&=~(1U<<(s->value-16));acknowledgements++;
  }
  return XHCI_CONTROL_OK;
}
static void fresh(void) {
  now=began=read_us=0;ready_us=2000;
  polls=acknowledgements=recoveries=0;changes=0;
  reset=hold=changes_published=disconnected=overcurrent=fail=false;
}
int main(void) {
  usb_hub_reset_info_t r;
  // Normal reset still verifies/acknowledges changes and observes recovery.
  fresh();assert(usb_hub_port_reset(1,&r)==USB_HUB_OK && r.speed==3);
  assert(acknowledgements==3 && recoveries==1 && !changes && now-began==52000);
  // Slow but successful GET_STATUS operations consume the reset budget.
  fresh();hold=true;read_us=100000;
  assert(usb_hub_port_reset(1,&r)==USB_HUB_RESET_TIMEOUT);
  assert(polls==5 && r.elapsed_ms==505 && !acknowledgements && !recoveries);
  // No new control operation may start once a polling delay expires it.
  fresh();hold=true;
  assert(usb_hub_port_reset(1,&r)==USB_HUB_RESET_TIMEOUT);
  assert(polls==499 && now-began==500000 && r.elapsed_ms==500);
  // Completion beyond the budget cannot begin acknowledgements/recovery.
  fresh();read_us=600000;
  assert(usb_hub_port_reset(1,&r)==USB_HUB_RESET_TIMEOUT);
  assert(polls==1 && r.elapsed_ms==601 && !acknowledgements && !recoveries);
  fresh();read_us=499000;
  assert(usb_hub_port_reset(1,&r)==USB_HUB_RESET_TIMEOUT && r.elapsed_ms==500);
  assert(polls==1 && !acknowledgements && !recoveries);
  fresh();read_us=498000;
  assert(usb_hub_port_reset(1,&r)==USB_HUB_OK && r.elapsed_ms==499);
  assert(acknowledgements==3 && recoveries==1);
  fresh();fail=true;
  assert(usb_hub_port_reset(1,&r)==USB_HUB_TRANSFER_FAILED && polls==1);
  fresh();disconnected=true;
  assert(usb_hub_port_reset(1,&r)==USB_HUB_DISCONNECTED && !acknowledgements);
  fresh();overcurrent=true;
  assert(usb_hub_port_reset(1,&r)==USB_HUB_OVERCURRENT && !acknowledgements);
  fresh();now=UINT64_MAX-1000;
  assert(usb_hub_port_reset(1,&r)==USB_HUB_OK && recoveries==1);
  fresh();assert(usb_hub_port_reset(0,&r)==USB_HUB_INVALID_PORT && !reset);
  puts("Hub reset: elapsed deadline, slow controls, expiry, errors, recovery and counter wrap PASS");
  puts("Control transport modeled; synchronous completion can still overrun the polling deadline.");
}
