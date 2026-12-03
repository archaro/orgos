#pragma once
#include "mmu.h"

// Inspect a captured static user root, independently of any live workload.
// Actual application content only; diagnostic page behaviour is retained.
bool kernel_user_instruction_valid(const mmu_address_space_t *space,
    vaddr_t pc, paddr_t *physical);
