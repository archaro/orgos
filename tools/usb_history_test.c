// Fixed native procedure exercising the production retained/unread ring.
#include <assert.h>
#include <stdio.h>
#include "../src/usb.c"
static unsigned int notifications;
uint64_t timer_now_us(void) { return 123456 + notifications; }
void usb_device_port_changed(uint8_t p, uint16_t s, uint16_t c) {
  assert(p == 1 && s == 1 && c == 1); notifications++;
}
int main(void) {
  usb_history_info_t info;
  usb_history_record_t a, b;
  usb_change_event_t legacy;
  usb_hub_port_t port = {.status=1,.change=1};
  usb_history_get_info(&info);
  assert(!info.retained && !info.oldest && !info.latest);
  assert(usb_history_inspect(1,&a)==USB_HISTORY_FUTURE);
  for (unsigned int i=1;i<=40;i++) {
    usb_change_enqueue(1,&port);
    // Exercise the destructive reader both before and after actual wrap.
    if (i%3==0) assert(usb_change_read(&legacy));
    usb_history_get_info(&info);
    assert(info.latest==i && info.retained==(i<16?i:16));
    assert(info.oldest==(i>16?i-15:1));
    assert(info.displaced==(i>16?i-16:0));
    unsigned int unread=change_count;
    assert(usb_history_inspect(i,&a)==USB_HISTORY_PRESENT);
    assert(usb_history_inspect(i,&b)==USB_HISTORY_PRESENT);
    assert(a.sequence==b.sequence && a.port==1 && a.status==1 && a.change==1);
    assert(a.observed_us==123455+i && a.epoch==i);
    assert(change_count==unread);
    assert(usb_history_inspect(i+1,&b)==USB_HISTORY_FUTURE);
    if(i>16) assert(usb_history_inspect(i-16,&b)==USB_HISTORY_LOST);
  }
  // A frozen 16-record traversal terminates while every lookup produces more.
  uint64_t bound=info.latest, sequence=info.oldest;
  unsigned int steps=0;
  for (;sequence<=bound;sequence++,steps++) {
    usb_change_enqueue(1,&port);
    assert(usb_history_inspect(sequence,&a)==USB_HISTORY_LOST);
  }
  assert(steps==16 && notifications==56 && change_stats.dropped>0);
  assert(usb_history_inspect(1,&a)==USB_HISTORY_LOST);
  while(usb_change_read(&legacy)) {}
  assert(history_count==16 && change_count==0);
  history_serial=UINT64_MAX;
  usb_change_enqueue(1,&port);
  usb_history_get_info(&info);
  assert(info.exhausted && !info.retained && info.latest==UINT64_MAX);
  assert(usb_history_inspect(UINT64_MAX,&a)==USB_HISTORY_LOST);
  assert(notifications==57 && usb_change_read(&legacy));
  puts("USB history: PASS (real wrap, two observers, legacy reads, loss, exhaustion)");
}
