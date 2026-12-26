#pragma once

#include "el0_context.h"
#include <stddef.h>

// One selected fixed development coordinator owns these references. Capture
// only from successful admission; an unexpected replacement must stay stale.
// This is coordinator state, not another lifetime or authority registry.
static process_ref_t diagnostic_processes[EL0_CONTEXT_COUNT];
static inline process_ref_t diagnostic_reference(unsigned int slot) {
  return (process_ref_t){slot, slot < EL0_CONTEXT_COUNT ?
      diagnostic_processes[slot].instance : 0};
}
static inline process_ref_t *diagnostic_created(unsigned int slot) {
  return slot < EL0_CONTEXT_COUNT ? &diagnostic_processes[slot] : NULL;
}
static inline bool diagnostic_retire(unsigned int slot) {
  process_ref_t process = diagnostic_reference(slot);
  if (!process.instance) return el0_context_empty(slot);
  if (!el0_context_associated(process) || !el0_context_terminate(process))
    return false;
  el0_context_reclaim_step();
  if (el0_context_destroy(process) != PROCESS_OK) return false;
  diagnostic_processes[slot] = (process_ref_t){slot,0};
  return true;
}
