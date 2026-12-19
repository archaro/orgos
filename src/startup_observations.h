#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
  bool board_valid, installed_valid, arm_valid, uart_firmware_valid;
  bool uart_configured;
  uint32_t board_revision, arm_base, arm_size;
  uint32_t uart_firmware_hz, uart_configured_hz;
  uint64_t installed_bytes;
} startup_observations_t;

// Record once from existing startup transactions, after UART configuration.
// No mailbox work, retry or refresh. Failed observations remain invalid/zero.
void startup_observations_record(bool board_valid, uint32_t revision,
    bool arm_valid, uint32_t arm_base, uint32_t arm_size,
    bool uart_valid, uint32_t firmware_uart_hz, uint32_t configured_uart_hz);
const startup_observations_t *startup_observations_get(void);
