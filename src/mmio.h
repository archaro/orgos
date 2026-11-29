#pragma once

#include <stdint.h>
#include "kernel_address.h"

#define MMIO_BASE 0xfe000000UL

static inline void mmio_write(uintptr_t reg, uint32_t value) {
  *(volatile uint32_t *)kernel_device_pointer(reg, 4) = value;
}

static inline uint32_t mmio_read(uintptr_t reg) {
  return *(volatile uint32_t *)kernel_device_pointer(reg, 4);
}

