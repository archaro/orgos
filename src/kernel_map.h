#pragma once
#include "kernel_layout.h"
#include "kernel_image_layout.h"
#define KERNEL_USER_TABLES 5U
#define KERNEL_RAM_REGIONS 8U
bool kernel_ram_valid(const physmem_map_t *memory);
// Zero on invalid geometry/image end. Count includes only active tables.
unsigned int kernel_upper_table_count(const physmem_map_t *memory,
    paddr_t image_end);
bool kernel_upper_build(mmu_address_space_t *space,
    const mmu_table_ref_t *tables, size_t count,
    const physmem_map_t *memory, const kernel_layout_t *layout);
bool kernel_user_build(mmu_address_space_t *space,
    const mmu_table_ref_t tables[KERNEL_USER_TABLES],
    const kernel_layout_t *layout, unsigned int id);
bool kernel_user_valid(const mmu_address_space_t *space,
    const kernel_layout_t *layout, unsigned int id);
bool kernel_upper_valid(const mmu_address_space_t *space,
    const physmem_map_t *memory, const kernel_layout_t *layout);
bool kernel_idle_valid(const mmu_address_space_t *space);
