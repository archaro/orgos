#pragma once
#include "execution_evidence.h"

// Inspect a live, authoritatively selected user space.
// Actual application content only; diagnostic page behaviour is retained.
void kernel_user_instruction_capture(const user_space_t *space,
    vaddr_t pc, instruction_evidence_t *evidence);
bool kernel_user_instruction_valid(const user_space_t *space,
    vaddr_t pc, paddr_t *physical);

// Expected absent physical-RAM alias topology, including empty L1 entries.
// Zero means this is not an expected absent low physical alias.
unsigned int kernel_user_alias_fault(const user_space_t *space,
    vaddr_t address);
