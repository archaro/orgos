#pragma once

// Fixed legacy serial-test reservations, independent of runtime capacity.
#define LEGACY_USER_SPACE_COUNT 2

// Static context layout, shared by C and preprocessed assembly.
// L1 slot 32 is outside RAM (slots 0..7) and PCIe MMIO (slot 24).
#define EL0_STACK_VA  0x800000000
#define EL0_STACK_TOP 0x800001000

// Fixed application build contract. These do not install any mappings.
// The independent linker script is preprocessed with this header.
#define EL0_APP_PAGE_SIZE 4096
#define EL0_STACK_GUARD_VA 0x7fffff000
#define EL0_APP_TEXT_VA 0x800010000
#define EL0_APP_TEXT_TOP 0x800030000
#define EL0_APP_RODATA_VA 0x800030000
#define EL0_APP_RODATA_TOP 0x800038000
#define EL0_APP_DATA_VA 0x800038000
#define EL0_APP_DATA_TOP 0x80003c000

#define EL0_APP_TEXT_BYTES (EL0_APP_TEXT_TOP - EL0_APP_TEXT_VA)
#define EL0_APP_RODATA_BYTES (EL0_APP_RODATA_TOP - EL0_APP_RODATA_VA)
#define EL0_APP_DATA_BYTES (EL0_APP_DATA_TOP - EL0_APP_DATA_VA)
#define EL0_STACK_BYTES (EL0_STACK_TOP - EL0_STACK_VA)
#define EL0_APP_DATA_PAGES (EL0_APP_DATA_BYTES / EL0_APP_PAGE_SIZE)
