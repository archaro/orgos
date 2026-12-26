#pragma once
#include "mmu.h"

// Inspect a captured static user root, independently of any live workload.
// Actual application content only; diagnostic page behaviour is retained.
bool kernel_user_instruction_valid(const user_space_t *space,
    vaddr_t pc, paddr_t *physical);

// Intended low-alias topology, derived only from linked diagnostic bounds.
// Zero means this is not an expected absent low physical alias.
unsigned int kernel_user_alias_fault(const user_space_t *space,
    vaddr_t address);
