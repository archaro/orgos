// Actual inexpensive owner setters and cached admission state, with a fixed
// managed-device observation. No transport or queues are replaced or drained.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/midi_auto.c"
static unsigned int inspections;
bool usb_get_device_at(unsigned int index,usb_device_t *device) {
  inspections++;
  if(index)return false;
  *device=(usb_device_t){.generation=7,.state=USB_DEVICE_ACTIVE};return true;
}
int main(void) {
  records[0]=(midi_auto_record_t){.generation=7,.pending=3,
    .next_attempt_us=999,.in_attempts=17,.out_attempts=23};
  midi_auto_record_t before[USB_MANAGED_DEVICE_CAPACITY];
  memcpy(before,records,sizeof(before));
  auto_state=(midi_auto_info_t){.enabled=true,.attempts=1,
    .started=1,.output_started=1,.last_generation=7};
  midi_auto_info_t info;
  midi_auto_set_enabled(false);
  assert(!inspections && !auto_state.enabled && !memcmp(before,records,sizeof(before)));
  assert(midi_auto_get_info(&info) && !info.enabled && info.input_pending==1 &&
      info.output_pending==1 && info.started==1 && info.output_started==1);
  unsigned int count=inspections;
  midi_auto_set_enabled(false);midi_auto_set_enabled(true);midi_auto_set_enabled(true);
  assert(inspections==count && auto_state.enabled &&
      !memcmp(before,records,sizeof(before)));
  puts("MIDI policy owner: no inspection/attachment/release; admission state preserved PASS");
}
