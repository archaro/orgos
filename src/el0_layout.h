#pragma once

// Static context layout, shared by C and preprocessed assembly.
// L1 slot 32 is outside RAM (slots 0..7) and PCIe MMIO (slot 24).
#define EL0_CONTEXT_COUNT 2
#define EL0_STACK_VA  0x800000000
#define EL0_STACK_TOP 0x800001000
