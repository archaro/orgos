#pragma once
#include "el0_context.h"

// Immediate native-fixture setup/inspection only. Tests retain explicit old
// values when exercising stale requests. This helper never enters firmware.
static inline process_ref_t test_reference(unsigned int slot) {
  el0_context_info_t info;
  return (process_ref_t){slot, slot < EL0_CONTEXT_COUNT &&
      el0_context_get_info(slot, &info) ? info.instance : 0};
}

static inline bool native_retire(process_ref_t process) {
  if (!process.instance) return el0_context_empty(process.slot);
  if (!el0_context_terminate(process)) return false;
  el0_context_reclaim_step();
  return el0_context_destroy(process)==PROCESS_OK;
}

// Explicit intended image for these native fixtures, never firmware policy.
static inline const application_t *test_application(void) {
  return application_catalogue_lookup(APPLICATION_DIAGNOSTIC);
}
