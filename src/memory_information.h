#pragma once
#include "fdt.h"

// Immutable validated boot inventory cache. No parser work under IPC claims.
void memory_information_init(void);
const fdt_memory_map_t *memory_information_fdt(void);
uint64_t memory_information_fdt_bytes(void);
