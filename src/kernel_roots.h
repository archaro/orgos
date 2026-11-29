#pragma once
#include "mmu_tables.h"
typedef struct {
  mmu_address_space_t *spaces[3], *active;
} kernel_roots_t;
bool kernel_roots_valid(const kernel_roots_t *roots);
bool kernel_roots_select(kernel_roots_t *roots, const mmu_address_space_t *space);
uint64_t kernel_root_lock(void);
void kernel_root_unlock(uint64_t flags);
bool kernel_root_hw_valid(paddr_t expected);
void kernel_root_write(paddr_t root);
__attribute__((noreturn)) void kernel_root_fatal(void);
