#pragma once

#include "el0_context.h"

typedef enum {
  EL0_CONTEXT_TRAP_FAULT,
  EL0_CONTEXT_TRAP_YIELD,
  EL0_CONTEXT_TRAP_EXIT
} el0_context_trap_t;

// Internal, statically linked workload policy. Classify only the existing
// SVC convention; this grants no exception ownership or fault recovery.
// The execution mechanism establishes ownership before calling this.
el0_context_trap_t el0_context_classify_svc(el0_workload_t workload,
    const exception_frame_t *frame);
