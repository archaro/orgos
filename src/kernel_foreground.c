#include "kernel_runtime.h"

#define HIGH __attribute__((section(".foreground.text"), noipa))
#ifdef __aarch64__
// Fixed scratch registers leave console_poll's bool return in w0 live.
#define RETURNED(index, label) \
  __asm__ volatile(".global " #label "\n" #label ":\n" \
      "adr x9, " #label "\nmov x10, sp\nstp x9, x10, [%0]" \
      : : "r"(&e->high[index]) : "x9", "x10", "memory")
#else
#define RETURNED(index, label) ((void)e)
#endif

HIGH void kernel_runtime_iteration(runtime_evidence_t *e) {
  kernel_runtime_services.usb();
  RETURNED(0, runtime_after_usb);
  kernel_runtime_services.midi();
  RETURNED(1, runtime_after_midi);
  bool console_work = kernel_runtime_services.poll();
  RETURNED(2, runtime_after_poll);
  if (!console_work) {
    kernel_runtime_services.delay(1U);
    RETURNED(3, runtime_after_delay);
  }
}
HIGH void kernel_foreground_loop(runtime_evidence_t *e) {
  for (;;)
    kernel_runtime_iteration(e);
}
