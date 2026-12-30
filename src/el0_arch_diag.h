#pragma once

// Fixed development-only fixtures; no application ABI or TLS convention.
#define EL0_ARCH_FAULT_COUNT 12
#define EL0_ARCH_FAULT_TP 0xd00d000000000001
#define EL0_ARCH_WATCHDOG_TP 0xbeef000000000123
#ifndef __ASSEMBLER__
#include "el0_context.h"
process_result_t el0_context_create_arch_fixture(unsigned int slot,
    const application_t *application, unsigned int test, process_ref_t *created);
bool el0_context_arch_tp(process_ref_t process, uint64_t *value);
bool development_arch_contexts(void);
static inline bool el0_arch_kernel_tp_zero(void) {
  uint64_t tp, ro;
  __asm__ volatile("mrs %0, tpidr_el0\n mrs %1, tpidrro_el0"
      : "=r"(tp), "=r"(ro));
  return !tp && !ro;
}
#endif
