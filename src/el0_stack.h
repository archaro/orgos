#pragma once

#include "mmu.h"
#include "el0_layout.h"

typedef struct {
  paddr_t read_physical;
  paddr_t write_physical;
  bool checked;
  bool valid;
} el0_stack_probe_t;

// Validate the selected owner's actual stack independently of peer existence.
// Neither operation dereferences a user VA or returns a CPU pointer.
bool el0_stack_probe(const user_space_t *space, el0_stack_probe_t *probe);
// Test low physical stack aliases of one actual, independently owned peer.
// Full mapping audits additionally exclude high aliases and all other backing.
bool el0_stack_peer_probe(const user_space_t *space, const user_space_t *peer);
