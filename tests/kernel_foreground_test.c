#include <assert.h>
#include <stdio.h>
#include "kernel_runtime.h"

runtime_evidence_t kernel_runtime_evidence;
static unsigned int sequence, delays;
static bool work;
void usb_service(void) { assert(sequence++ == 0); }
void console_midi_service(void) { assert(sequence++ == 1); }
bool console_poll(void) { assert(sequence++ == 2); return work; }
void timer_delay_ms(uint32_t ms) { assert(sequence++ == 3 && ms == 1); delays++; }
const kernel_services_t kernel_runtime_services = {
  runtime_usb, runtime_midi, runtime_poll, runtime_delay
};
int main(void) {
  for (unsigned int iteration = 0; iteration < 4; iteration++) {
    work = iteration % 2;
    sequence = 0;
    kernel_runtime_iteration(&kernel_runtime_evidence);
    assert(sequence == (work ? 3U : 4U));
    for (unsigned int i = 0; i < 3; i++) {
      assert(kernel_runtime_evidence.entered[i] == iteration+1);
      assert(kernel_runtime_evidence.completed[i] == iteration+1);
    }
  }
  assert(delays == 2 && kernel_runtime_evidence.completed[3] == 2);
  puts("Foreground iteration, typed low adapters and returns (native): PASS");
  return 0;
}
