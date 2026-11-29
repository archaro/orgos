#pragma once
#include "address.h"
#include <stdbool.h>
#include <stddef.h>

#define KERNEL_BASE 0xffffff8000000000ULL
#define KERNEL_RAM_LIMIT (8ULL << 30)
// Checked numeric conversions. A valid numeric alias is not proof that a
// firmware-described RAM bank is present; allocation/FDT/MMU own that check.
bool kernel_ram_address(paddr_t pa, uint64_t size, vaddr_t *va);
bool kernel_device_address(paddr_t pa, uint64_t size, vaddr_t *va);
bool kernel_physical_address(vaddr_t va, uint64_t size, paddr_t *pa);
// CPU access boundaries, independently modelled by native driver fixtures.
void *kernel_ram_pointer(paddr_t pa, size_t size);
void *kernel_device_pointer(paddr_t pa, size_t size);
bool kernel_pointer_physical(const void *pointer, size_t size, paddr_t *pa);
