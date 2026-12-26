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
static inline bool diagnostic_reset(unsigned int slot) {
  if (!el0_context_reset(diagnostic_reference(slot))) return false;
  diagnostic_processes[slot] = (process_ref_t){slot, 0};
  return true;
}
