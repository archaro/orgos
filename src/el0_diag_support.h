#pragma once

#include "el0_context.h"

// Diagnostic structure comparisons only; no workload oracle or mutation.
bool el0_diag_same_context(const el0_context_info_t *a,
    const el0_context_info_t *b);
bool el0_diag_same_mappings(const mmu_info_t *a, const mmu_info_t *b);
// Separate checks preserve refusal messages and never discard workloads.
bool el0_diag_idle_ready(void);
bool el0_diag_contexts_empty(void);
