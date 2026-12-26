#pragma once
#include "mmu.h"
#include "exceptions.h"
#include "execution_evidence.h"

typedef struct { uint64_t pc, sp; } kernel_observation_t;
typedef struct {
  bool observed, complete, verified;
  bool handler_mapping_valid, stack_mapping_valid, interrupted_mapping_valid;
  uint64_t sequence; // Boot-unique capture generation; binds multipart reads.
  execution_evidence_t execution;
  uint32_t source;
  uint64_t entry, handler, sp, count_before, count_after, vbar;
  paddr_t handler_pa, stack_pa, interrupted_pa;
  mmu_info_t mmu;
  exception_frame_t frame;
  bool redirected;
  exception_frame_t continuation;
  mmu_info_t returned_mmu;
} kernel_irq_record_t;
#ifdef __aarch64__
__attribute__((always_inline)) static inline void
kernel_observe(kernel_observation_t *o) {
  __asm__ volatile("adr %0,.\nmov %1,sp" : "=r"(o->pc), "=r"(o->sp));
}
#else
void kernel_observe(kernel_observation_t *o); // Native hardware boundary.
#endif
void kernel_irq_arm(void);
void kernel_irq_clear(void);
// Pure locked copy. False only for NULL output; no live mapping audit.
bool kernel_irq_read(kernel_irq_record_t records[2]);
bool kernel_sync_read(kernel_observation_t *vector, kernel_observation_t *handler);
bool kernel_execution_probe(kernel_observation_t observed[3], uint64_t *result);
extern kernel_observation_t kernel_foreground_observation;

// Private hardware helpers for exception diagnostics.
uint64_t kernel_irq_lock(void);
void kernel_irq_unlock(uint64_t flags);
uint64_t kernel_read_vbar(void);
