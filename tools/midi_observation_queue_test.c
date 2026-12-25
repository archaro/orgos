// Exercise actual cable-local queues and their non-consuming getter.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/midi_input.c"

static midi_input_record_t *fresh(void) {
  midi_input_record_t *input = &inputs[0];
  *input = (midi_input_record_t){0};
  input->info.generation = 7;
  input->info.cables = 16;
  input->info.attached = true;
  input->info.open_cables = UINT16_MAX;
  assert(midi_usb_bridge_init(&input->bridge, 16));
  return input;
}

static void cable_order_and_wrap(void) {
  midi_input_record_t *input = fresh();
  for (unsigned int pass = 0; pass < 3; pass++) {
    for (unsigned int i = 0; i < MIDI_INPUT_QUEUE_CAPACITY; i++) {
      usb_midi_event_t packet = {.cable=15, .cin=0xb, .length=3,
        .data={0xbf, 0x66, (uint8_t)i}};
      assert(input_accept(7, &packet, input));
      packet.cable = 0;
      packet.data[2] = (uint8_t)(i + 64);
      assert(input_accept(7, &packet, input));
    }
    // Alternating readers choose their own order across independent FIFOs.
    for (unsigned int i = 0; i < MIDI_INPUT_QUEUE_CAPACITY; i++) {
      midi_input_event_t event;
      assert(midi_input_read_cable(7, 0, &event));
      assert(event.generation == 7 && event.cable == 0 &&
          event.event.type == MIDI_STREAM_SHORT &&
          event.event.message.data[1] == i + 64);
      assert(midi_input_read_cable(7, 15, &event));
      assert(event.cable == 15 && event.event.message.data[1] == i);
    }
    assert(!input->info.queue_depth && !input->info.pending_aborts);
  }
}

static void unopened_cable(void) {
  midi_input_record_t *input = fresh();
  input->info.open_cables = 1;
  usb_midi_event_t packet = {.cable=15, .cin=4, .length=3,
    .data={0xf0, 1, 2}};
  assert(input_accept(7, &packet, input));
  assert(input->info.unclaimed_packets == 1 && !input->info.queue_depth &&
      !input->bridge.parsers[15].in_sysex);
  packet.cable = 0;
  assert(input_accept(7, &packet, input));
  assert(input->info.queue_depth == 3 && input->bridge.parsers[0].in_sysex);
}

static void overflow_abort_and_peer(void) {
  midi_input_record_t *input = fresh();
  usb_midi_event_t packet = {.cable=0, .cin=4, .length=3,
    .data={0xf0, 1, 2}};
  assert(input_accept(7, &packet, input)); // BEGIN, DATA 1, DATA 2.
  packet = (usb_midi_event_t){.cable=0, .cin=0xf, .length=1, .data={0xf8}};
  for (unsigned int i = 3; i < MIDI_INPUT_QUEUE_CAPACITY; i++)
    assert(input_accept(7, &packet, input));
  packet = (usb_midi_event_t){.cable=0, .cin=4, .length=3, .data={3, 4, 5}};
  assert(input_accept(7, &packet, input)); // Reject the entire proposed batch.
  assert(input->info.cable[0].data_lost && input->info.pending_aborts == 1 &&
      input->info.queue_depth == MIDI_INPUT_QUEUE_CAPACITY &&
      input->info.sysex_bytes == 2 && !input->info.sysex_ends);
  assert(input_accept(7, &packet, input)); // Loss remains sticky.
  packet = (usb_midi_event_t){.cable=15, .cin=0xb, .length=3,
    .data={0xbf, 0x66, 42}};
  assert(input_accept(7, &packet, input));
  midi_input_event_t event;
  assert(midi_input_read_cable(7, 15, &event) &&
      event.event.message.data[1] == 42);
  for (unsigned int i = 0; i < MIDI_INPUT_QUEUE_CAPACITY; i++) {
    assert(midi_input_read_cable(7, 0, &event));
    assert(event.event.type == (i == 0 ? MIDI_STREAM_SYSEX_BEGIN :
        i < 3 ? MIDI_STREAM_SYSEX_DATA : MIDI_STREAM_SHORT));
    if (i == 1 || i == 2) assert(event.event.byte == i);
    assert(input->info.pending_aborts == 1);
  }
  assert(midi_input_read_cable(7, 0, &event) &&
      event.event.type == MIDI_STREAM_SYSEX_ABORT);
  assert(!midi_input_read_cable(7, 0, &event) &&
      !input->info.pending_aborts && input->info.cable[0].data_lost);
  assert(input->info.cable[0].overflow_packets == 1 &&
      input->info.cable[0].dropped_packets == 2 &&
      !input->info.cable[15].data_lost);
}

static void disconnect_abort(void) {
  midi_input_record_t *input = fresh();
  usb_midi_event_t packet = {.cable=15, .cin=4, .length=3,
    .data={0xf0, 6, 7}};
  assert(input_accept(7, &packet, input));
  input_detach(input);
  assert(input->info.lost && !input->info.attached &&
      !input_accept(7, &packet, input));
  const midi_stream_event_type_t expected[] = {MIDI_STREAM_SYSEX_BEGIN,
    MIDI_STREAM_SYSEX_DATA, MIDI_STREAM_SYSEX_DATA, MIDI_STREAM_SYSEX_ABORT};
  midi_input_event_t event;
  for (unsigned int i = 0; i < sizeof(expected)/sizeof(expected[0]); i++) {
    assert(midi_input_read_cable(7, 15, &event) &&
        event.event.type == expected[i] && event.generation == 7);
  }
  assert(!midi_input_read_cable(7, 15, &event));
  memset(&event, 0xff, sizeof(event));
  assert(!midi_input_read_cable(7, 16, &event));
  midi_input_event_t zero = {0};
  assert(!memcmp(&event, &zero, sizeof(event)));
}

int main(void) {
  assert(midi_input_backpressure_selftest());
  midi_input_record_t *input=fresh();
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
  assert(midi_input_read_cable(7,15,&event));
  assert(input->info.queue_depth==MIDI_INPUT_QUEUE_CAPACITY-1);
  cable_order_and_wrap();
  unopened_cable();
  overflow_abort_and_peer();
  disconnect_abort();
  puts("MIDI input: PASS (cable order/wrap, atomic overflow, peer isolation, retained ABORT, getters)");
}
