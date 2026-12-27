#pragma once
#include "mmu_tables.h"
#include "physmem.h"
#include "el0_layout.h"

// Physical section extents; kernel symbols themselves are high VMAs.
typedef struct { paddr_t start, end; } kernel_range_t;
typedef struct {
  kernel_range_t kernel, text, el0_text, rodata, data, bss, stack;
  kernel_range_t application_storage;
} kernel_layout_t;

