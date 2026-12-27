#pragma once
#include <stdbool.h>
#include <orgos/runtime.h>
#include <memory_abi.h>

typedef struct {
  orgos_status_t status;
  bool bad_reply; // Distinguishes malformed transport/encoding from service errors.
} orgos_memory_call_t;

typedef struct {
  bool board_valid, installed_valid, arm_valid, uart_firmware_valid;
  bool uart_configured, mapped_valid, allocator_valid, fdt_valid, physical_valid;
  uint32_t board_revision, uart_firmware_hz, uart_configured_hz, uart_source;
  uint64_t installed_bytes, arm_size, mapped_bytes, page_size;
  uint64_t total_pages, reserved_pages, allocated_pages, free_pages;
  uint32_t fdt_banks, fdt_reservations, address_cells, size_cells;
  uint32_t physical_banks, physical_reservations;
  uint64_t physical_bytes, fdt_bytes;
  bool user_accounting_valid;
  uint64_t permanent_bytes, image_storage_bytes, process_metadata_bytes;
  uint64_t user_pages, live_process_pages, retained_process_pages;
  uint64_t quarantined_user_pages, unadmitted_user_pages;
} orgos_memory_summary_t;

typedef struct {
  orgos_memory_call_t call;
  orgos_memory_summary_t info; // Zero on failure; validity is separate from status.
} orgos_memory_summary_result_t;

typedef struct {
  orgos_memory_call_t call;
  bool valid;
  uint64_t base;
} orgos_memory_address_result_t;

typedef struct {
  uint32_t state, index, kind;
  uint64_t base, size;
} orgos_memory_record_t;

typedef struct {
  orgos_memory_call_t call;
  orgos_memory_record_t record;
} orgos_memory_record_result_t;

// Single bounded calls, no output, traversal, allocation or automatic retries.
// Successful unavailable observations keep status OK with validity/state tags.
orgos_memory_summary_result_t orgos_memory_get_summary(void);
orgos_memory_address_result_t orgos_memory_get_startup_address(void);
orgos_memory_record_result_t orgos_memory_get_fdt_bank(uint32_t index);
orgos_memory_record_result_t orgos_memory_get_fdt_reservation(uint32_t index);
orgos_memory_record_result_t orgos_memory_get_physical_bank(uint32_t index);
orgos_memory_record_result_t orgos_memory_get_physical_reservation(uint32_t index);
