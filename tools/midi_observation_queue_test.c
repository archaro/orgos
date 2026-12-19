// Exercise actual cable-local queues and their non-consuming getter.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/midi_input.c"
int main(void) {
  assert(midi_input_backpressure_selftest());
  midi_input_record_t *input=&inputs[0];
  input->info.generation=7;input->info.cables=16;input->info.attached=true;
  midi_usb_bridge_init(&input->bridge,16);
  usb_midi_event_t packet={.cable=15,.cin=0xb,.length=3,
    .data={0xbf,0x66,0}};
  for(unsigned int i=0;i<=MIDI_INPUT_QUEUE_CAPACITY;i++)
    assert(input_accept(7,&packet,input));
  assert(input->info.cable[15].data_lost && input->info.fifo_losses==1);
  midi_input_record_t before=*input;
  for(unsigned int i=0;i<4;i++) {
    midi_input_info_t info;
    assert(midi_input_get_info(7,&info));
    assert(info.queue_depth==MIDI_INPUT_QUEUE_CAPACITY &&
        info.cable[15].overflow_packets==1 && info.cable[0].queue_depth==0);
    assert(!memcmp(input,&before,sizeof(before)));
  }
  midi_input_event_t event;
  assert(input_read_matching(input,15,&event));
  assert(input->info.queue_depth==MIDI_INPUT_QUEUE_CAPACITY-1);
  puts("MIDI input: PASS (real cable 15 overflow, getter preserves queue/parser/ABORT)");
}
