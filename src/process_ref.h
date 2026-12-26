#pragma once

#include <stdint.h>

// Kernel-private exact association, never a credential. Zero instance means
// no process; slot zero is valid. The context owner validates associations.
typedef struct {
  unsigned int slot;
  uint64_t instance;
} process_ref_t;
