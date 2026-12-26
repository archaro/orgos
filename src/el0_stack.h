#pragma once

#include "mmu.h"
#include "el0_layout.h"

typedef struct {
  paddr_t read_physical;
  paddr_t write_physical;
  bool checked;
  bool valid;
} el0_stack_probe_t;

// Call under the selected root with explicit owner and peer descriptions.
// The peer is a test/provisioning choice, never inferred from a PA.
// Never dereferences a user VA or returns a CPU pointer. Tests hardware EL0 AP translations and software XN bits.
bool el0_stack_probe(const user_space_t *space, const user_space_t *peer,
    el0_stack_probe_t *probe);
