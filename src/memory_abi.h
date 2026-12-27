#pragma once

#define IPC_ENDPOINT_MEMORY 5
#define IPC_MEMORY_SUMMARY 0
#define IPC_MEMORY_STARTUP_ADDRESS 1
#define IPC_MEMORY_FDT_BANK 2
#define IPC_MEMORY_FDT_RESERVATION 3
#define IPC_MEMORY_PHYSICAL_BANK 4
#define IPC_MEMORY_PHYSICAL_RESERVATION 5

#define IPC_MEMORY_SUMMARY_SIZE 208
#define IPC_MEMORY_ADDRESS_SIZE 16
#define IPC_MEMORY_INDEX_SIZE 8
#define IPC_MEMORY_RECORD_SIZE 32

// Stable wire capacities, checked against authoritative kernel definitions.
#define IPC_MEMORY_BANK_CAPACITY 16
#define IPC_MEMORY_FDT_RESERVATION_CAPACITY 64
#define IPC_MEMORY_PHYSICAL_RESERVATION_CAPACITY 67
#define IPC_MEMORY_PAGE_BYTES 4096
#define IPC_MEMORY_KERNEL_CAPACITY 16777216

#define IPC_MEMORY_RECORD_PRESENT 0
#define IPC_MEMORY_RECORD_END 1
#define IPC_MEMORY_RECORD_UNAVAILABLE 2
#define IPC_MEMORY_KIND_BANK 0
#define IPC_MEMORY_KIND_FDT_HEADER 1
#define IPC_MEMORY_KIND_FDT_NODE 2
#define IPC_MEMORY_KIND_KERNEL 3
#define IPC_MEMORY_KIND_ORIGINAL_FDT 4
#define IPC_MEMORY_KIND_LOW_PAGE 5
#define IPC_MEMORY_UART_UNAVAILABLE 0
#define IPC_MEMORY_UART_FIRMWARE 1
#define IPC_MEMORY_UART_FALLBACK 2

// SUMMARY: bools at 0..6 (board/installed/ARM/UART-fw/UART-config/mapped/page),
// reserved byte 7; u32 revision/UART-fw Hz/UART-config Hz/source at 8/12/16/20;
// u64 installed/ARM-size/mapped/page-size/total/reserved/allocated/free at
// 24/32/40/48/56/64/72/80. Bools FDT/physical valid at 88/89, zeros 90..95.
// u32 FDT bank/reservation counts/address-cells/size-cells at 96/100/104/108;
// u32 physical bank/reservation counts at 112/116; u64 physical/FDT described
// bytes at 120/128. Invalid observations have zero associated fields.
// ADDRESS: ARM-valid bool at 0, zeros 1..7, u64 startup ARM base at 8.
// INDEX: u32 index at 0, reserved u32 zero at 4.
// RECORD: u32 result/index/kind/reserved-zero at 0/4/8/12, u64 base/size at
// 16/24. Non-PRESENT replies have zero kind/base/size. Index==count is END;
// index>count is EINVAL; unavailable inventories yield UNAVAILABLE.

// SUMMARY extension: bool user-accounting-valid at 136, zeros 137..143;
// u64 permanent reservation/shared image storage/fixed process metadata at
// 144/152/160 (subsets, not extra allocations). User allocation page counts:
// total/live-process/retained-process/quarantined/unadmitted at 168..200.
// The four categories sum to user total, itself a subset of allocated pages.
