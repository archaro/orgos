#pragma once

#include <stdint.h>
#include <stdbool.h>

// Physical address supplied by the firmware.
// Defined in fdt.c and populated by boot.S.
extern uint64_t firmware_fdt_address;

typedef struct {
  uint64_t address;
  uint32_t total_size;
  uint32_t version;
  uint32_t last_compatible_version;
  uint32_t structure_offset;
  uint32_t strings_offset;
  uint32_t reservations_offset;
  uint32_t structure_size;
  uint32_t strings_size;
} fdt_info_t;

bool fdt_init(void);
bool fdt_get_info(fdt_info_t *info);


// Fixed capacities for the initial read-only parser.
// A normal Raspberry Pi 4 FDT should fit comfortably.
// Exceeding a limit causes parsing to fail rather
// than silently discarding memory reservations.
#include "memory_limits.h"
#define FDT_MAX_RESERVATIONS 64U

typedef struct {
  uint64_t address;
  uint64_t size;
} fdt_memory_range_t;

typedef enum {
  FDT_RESERVE_HEADER,
  FDT_RESERVE_NODE
} fdt_reservation_kind_t;

typedef struct {
  fdt_memory_range_t range;
  fdt_reservation_kind_t kind;
} fdt_reservation_t;

typedef struct {
  fdt_memory_range_t banks[FDT_MAX_MEMORY_BANKS];
  unsigned int bank_count;

  fdt_reservation_t reservations[FDT_MAX_RESERVATIONS];
  unsigned int reservation_count;

  uint32_t address_cells;
  uint32_t size_cells;
} fdt_memory_map_t;

// Requires the relocated blob and a complete checked structure traversal.
// A valid output pointer is cleared on failure; no partial inventory escapes.
bool fdt_get_memory_map(fdt_memory_map_t *map);

#define FDT_STORAGE_CAPACITY (128U * 1024U)

bool fdt_relocate(void);
uint64_t fdt_original_address(void);

#define FDT_MAX_DMA_CELLS 32U

typedef struct {
  uint32_t dma_cells[FDT_MAX_DMA_CELLS];
  unsigned int dma_cell_count;
  uint32_t scb_cells[8];
  unsigned int scb_cell_count;
  uint32_t child_address_cells;
  uint32_t parent_address_cells;
  uint32_t size_cells;
} fdt_pcie_dma_t;

// Requires exactly one matching controller and a complete checked structure.
// A valid output pointer is cleared on failure, including ambiguous matches.
bool fdt_get_pcie_dma(fdt_pcie_dma_t *result);
