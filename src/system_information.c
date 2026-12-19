#include "system_information.h"

static bool initialized, fdt_valid, dma_valid;
static fdt_info_t metadata;
static fdt_pcie_dma_t dma;
void system_information_init(void) {
  if (initialized) return;
  initialized = true;
  fdt_valid = fdt_get_info(&metadata);
  dma_valid = fdt_get_pcie_dma(&dma) &&
      dma.dma_cell_count <= FDT_MAX_DMA_CELLS && dma.scb_cell_count <= 8;
}
const fdt_info_t *system_information_fdt(void) {
  return fdt_valid ? &metadata : 0;
}
const fdt_pcie_dma_t *system_information_dma(void) {
  return dma_valid ? &dma : 0;
}
bool system_information_dma_decoded(uint64_t *bus, uint64_t *cpu,
    uint64_t *bytes, uint32_t *space) {
  if (!dma_valid || dma.child_address_cells != 3 ||
      dma.parent_address_cells != 2 || dma.size_cells != 2 ||
      dma.dma_cell_count != 7 || dma.dma_cells[0] != 0x02000000U)
    return false;
  uint64_t b = (uint64_t)dma.dma_cells[1] << 32 | dma.dma_cells[2];
  uint64_t c = (uint64_t)dma.dma_cells[3] << 32 | dma.dma_cells[4];
  uint64_t n = (uint64_t)dma.dma_cells[5] << 32 | dma.dma_cells[6];
  if (!n || n > UINT64_MAX - b || n > UINT64_MAX - c) return false;
  *bus = b; *cpu = c; *bytes = n; *space = dma.dma_cells[0];
  return true;
}
