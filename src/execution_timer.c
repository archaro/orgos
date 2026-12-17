#include "execution_timer.h"
#include "gic.h"

uint64_t execution_timer_frequency(void) {
  uint64_t value;
  __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(value));
  return value;
}

uint64_t execution_timer_now(void) {
  uint64_t value;
  __asm__ volatile("isb\nmrs %0, cntpct_el0" : "=r"(value) :: "memory");
  return value;
}

uint64_t execution_timer_control(void) {
  uint64_t value;
  __asm__ volatile("mrs %0, cntp_ctl_el0" : "=r"(value));
  return value;
}

bool execution_timer_irqs_enabled(void) {
  uint64_t flags;
  __asm__ volatile("mrs %0, daif" : "=r"(flags));
  return !(flags & 0x80U);
}

void execution_timer_stop(void) {
  // Deassert the level source BEFORE GIC pending clear or EOI. ISTATUS is
  // UNKNOWN with ENABLE=0; never use disabled ISTATUS to infer expiry.
  uint64_t masked = 2;
  __asm__ volatile("msr cntp_ctl_el0, %0\nisb" :: "r"(masked) : "memory");
  gic_execution_timer_stop();
}

void execution_timer_start(uint64_t deadline) {
  __asm__ volatile("msr cntp_cval_el0, %0\nisb" ::
      "r"(deadline) : "memory");
  uint64_t enabled = 1;
  __asm__ volatile("msr cntp_ctl_el0, %0\nisb" ::
      "r"(enabled) : "memory");
  gic_enable_irq(GIC_IRQ_EXECUTION_TIMER);
}

bool execution_timer_init(void) {
  // Do not grant EL0 access to counters/timer controls through firmware state.
  __asm__ volatile("msr cntkctl_el1, xzr\nisb" ::: "memory");
  execution_timer_stop();
  return execution_timer_frequency() && gic_execution_timer_prepare();
}
