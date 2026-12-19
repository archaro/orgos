#include "memory_information.h"

static fdt_memory_map_t firmware;
static bool valid, initialized;
static uint64_t described_bytes;

void memory_information_init(void) {
  if (initialized)
    return;
  initialized = true;
  if (!fdt_get_memory_map(&firmware) ||
      firmware.bank_count > FDT_MAX_MEMORY_BANKS ||
      firmware.reservation_count > FDT_MAX_RESERVATIONS)
    return;
  for (unsigned int i = 0; i < firmware.bank_count; i++) {
    uint64_t size = firmware.banks[i].size;
    if (size > UINT64_MAX - described_bytes)
      return;
    described_bytes += size;
  }
  valid = true;
}

const fdt_memory_map_t *memory_information_fdt(void) {
  return valid ? &firmware : 0;
}

uint64_t memory_information_fdt_bytes(void) {
  return valid ? described_bytes : 0;
}
