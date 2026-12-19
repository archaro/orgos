#pragma once
#include "fdt.h"

void system_information_init(void);
const fdt_info_t *system_information_fdt(void);
const fdt_pcie_dma_t *system_information_dma(void);
// Only the existing PCI memory-space 3/2/2, single-tuple encoding is decoded.
bool system_information_dma_decoded(uint64_t *bus, uint64_t *cpu,
    uint64_t *bytes, uint32_t *space);
