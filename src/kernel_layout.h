#pragma once
#include "mmu_tables.h"
#include "physmem.h"

// Physical section extents; kernel symbols themselves are high VMAs.
typedef struct { paddr_t start, end; } kernel_range_t;
typedef struct {
  kernel_range_t kernel, text, el0_text, rodata, data, bss, stack;
  // Linked reservations, not process ownership or expected user mappings.
  kernel_range_t static_stacks[2], static_data[2], application_storage;
} kernel_layout_t;

