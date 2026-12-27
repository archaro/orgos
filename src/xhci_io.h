#pragma once

// CPU barrier boundary; MMIO/cache ownership remains with the driver.
#ifdef __aarch64__
static inline void xhci_io_barrier(void) {
  __asm__ volatile("dsb sy" ::: "memory");
}
#else
void xhci_io_barrier(void); // Native hardware model.
#endif
