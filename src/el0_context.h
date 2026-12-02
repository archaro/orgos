#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "exceptions.h"
#include "el0_stack.h"

typedef enum {
  EL0_CONTEXT_EMPTY,
  EL0_CONTEXT_READY,
  EL0_CONTEXT_RUNNING,
  EL0_CONTEXT_YIELDED,
  EL0_CONTEXT_EXITED,
  EL0_CONTEXT_FAULTED
} el0_context_state_t;

typedef struct {
  el0_context_state_t state;
  uint64_t resumptions;
  uint64_t yields;
  uint64_t result;
  uint64_t kernel_failures;
  uint64_t expected_daif;
  vaddr_t virtual_stack;
  paddr_t physical_stack;
  el0_stack_probe_t stack_mapping;
  bool address_space_ok;
  uint64_t address_space_root;
  uint64_t entered_root;  // Actual TTBR0 read at the assembly entry callback.
  uint64_t trapped_root; // Actual TTBR0 on the owned synchronous exception.
  uint64_t restored_root; // Actual TTBR0 read before the trusted EL1 return.
} el0_context_info_t;

typedef struct {
  exception_frame_t frame; // Includes raw ESR/FAR, fault PC and every GPR.
  bool far_valid;
  unsigned int context_id;
} el0_context_fault_t;

// Two static slots, foreground only. The trusted caller supplies initial
// GPRs, a linked user-code PC, aligned private-stack SP and EL0t/NZCV.
// DAIF is inherited from the trusted EL1 continuation on first entry.
// Start accepts EMPTY/EXITED, clears owned backing and copies the frame;
// it does not initialize workload data. No allocation or loading occurs.
bool el0_context_start(unsigned int id, const exception_frame_t *initial);
bool el0_context_resume(unsigned int id);
// Reset discards only this slot and its raw fault. READY/YIELDED/FAULTED
// retain stack ownership until reset. No mutation during any transition.
bool el0_context_reset(unsigned int id);
bool el0_context_get_info(unsigned int id, el0_context_info_t *info);
// Read-only copies; no private mutable context or transient frame escapes.
bool el0_context_get_frame(unsigned int id, exception_frame_t *frame);
// Returns false (and clears the output) unless a fault record is retained.
bool el0_context_get_fault(unsigned int id, el0_context_fault_t *fault);
bool el0_context_owns_stack(unsigned int id);
// Foreground user-memory admission: quiescent READY/YIELDED, idle TTBR0,
// and the slot's original immutable address space and private backing.
bool el0_context_user_memory_ready(unsigned int id);
bool el0_context_handle_exception(exception_frame_t *frame);
