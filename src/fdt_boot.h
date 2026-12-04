#pragma once

// Fixed-header bounds shared with the pre-clear physical bootstrap guard.
// Firmware still supplies a trusted RAM pointer; no bank discovery yet.
#define FDT_MAGIC 0xd00dfeed
#define FDT_MAX_SIZE 0x01000000
#define FDT_HEADER_SIZE 40
#define FDT_BOOT_LIMIT 0xfc000000
