#include "kernel_runtime.h"
#include "usb.h"
#include "console_midi.h"
#include "console.h"
#include "timer.h"

extern runtime_evidence_t kernel_runtime_evidence;
#ifdef __aarch64__
#define LOW_ENTRY(index, label) do { \
  uint64_t pc, sp, lr; \
  __asm__ volatile(".global " #label "\n" #label ":\n" \
      "adr %0, " #label "\nmov %1, sp\nmov %2, x30" \
      : "=r"(pc), "=r"(sp), "=r"(lr) : : "memory"); \
  kernel_runtime_evidence.low_pc[index] = pc; \
  kernel_runtime_evidence.low_sp[index] = sp; \
  kernel_runtime_evidence.caller[index] = lr; \
  kernel_runtime_evidence.entered[index]++; \
} while (0)
#else
#define LOW_ENTRY(index, label) kernel_runtime_evidence.entered[index]++
#endif
#define ADAPTER __attribute__((noipa))
ADAPTER void runtime_usb(void) {
  LOW_ENTRY(0, runtime_usb_site);
  usb_service();
  kernel_runtime_evidence.completed[0]++;
}
ADAPTER void runtime_midi(void) {
  LOW_ENTRY(1, runtime_midi_site);
  console_midi_service();
  kernel_runtime_evidence.completed[1]++;
}
ADAPTER bool runtime_poll(void) {
  LOW_ENTRY(2, runtime_poll_site);
  bool work = console_poll();
  kernel_runtime_evidence.completed[2]++;
  return work;
}
ADAPTER void runtime_delay(uint32_t ms) {
  LOW_ENTRY(3, runtime_delay_site);
  timer_delay_ms(ms);
  kernel_runtime_evidence.completed[3]++;
}
