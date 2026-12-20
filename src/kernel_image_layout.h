#pragma once
#include "memory_limits.h"

// Shared by physical assembly, C and the preprocessed linker script.
// These are numeric geometry/capacity values, never CPU pointers.
#define KERNEL_IMAGE_LIMIT 0x01000000
#define KERNEL_IMAGE_PAGE_SIZE 4096
#define KERNEL_IMAGE_BLOCK_SIZE 0x200000
#define KERNEL_IMAGE_L3_CAPACITY \
  (KERNEL_IMAGE_LIMIT / KERNEL_IMAGE_BLOCK_SIZE)
#define KERNEL_UPPER_BASE_TABLES 10
#define KERNEL_RAM_L3_CAPACITY (2 * FDT_MAX_MEMORY_BANKS)
#define KERNEL_UPPER_TABLE_CAPACITY \
  (KERNEL_UPPER_BASE_TABLES + KERNEL_IMAGE_L3_CAPACITY + \
   KERNEL_RAM_L3_CAPACITY)
// Bootstrap precedes FDT parsing and retains its fixed provisional map.
#define KERNEL_BOOT_TABLE_PAGES \
  (KERNEL_UPPER_BASE_TABLES + KERNEL_IMAGE_L3_CAPACITY + 3)

#ifndef __ASSEMBLER__
#ifndef KERNEL_LINKER_SCRIPT
#include "address.h"

// Subtract before rounding: no overflowing end + block - 1 expression.
static inline unsigned int kernel_image_blocks(paddr_t end) {
  return !end || end > KERNEL_IMAGE_LIMIT ? 0 :
      (unsigned int)((end - 1) / KERNEL_IMAGE_BLOCK_SIZE + 1);
}
#endif
#endif
