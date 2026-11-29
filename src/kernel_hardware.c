#include "kernel_status.h"
uint64_t kernel_irq_lock(void) {
  uint64_t flags;
  __asm__ volatile("mrs %0,daif\nmsr daifset,#0xf" : "=r"(flags) : : "memory");
  return flags;
}
void kernel_irq_unlock(uint64_t flags) {
  __asm__ volatile("msr daif,%0" : : "r"(flags) : "memory");
}
uint64_t kernel_read_vbar(void) {
  uint64_t vbar;
  __asm__ volatile("mrs %0,vbar_el1" : "=r"(vbar));
  return vbar;
}
