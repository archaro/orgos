#pragma once
#include "el0_context.h"

// Immediate native-fixture setup/inspection only. Tests retain explicit old
// values when exercising stale requests. This helper never enters firmware.
static inline process_ref_t test_reference(unsigned int slot) {
  el0_context_info_t info;
  return (process_ref_t){slot, slot < EL0_CONTEXT_COUNT &&
      el0_context_get_info(slot, &info) ? info.instance : 0};
}
