#include "startup_observations.h"
#include "board.h"

static startup_observations_t observations;
static bool recorded;

void startup_observations_record(bool board_valid, uint32_t revision,
    bool arm_valid, uint32_t arm_base, uint32_t arm_size,
    bool uart_valid, uint32_t firmware_uart_hz, uint32_t configured_uart_hz) {
  if (recorded)
    return;
  uint32_t mib = board_valid ? board_ram_mib(revision) : 0;
  observations = (startup_observations_t){
    .board_valid = board_valid, .board_revision = board_valid ? revision : 0,
    .installed_valid = mib != 0, .installed_bytes = (uint64_t)mib << 20,
    .arm_valid = arm_valid, .arm_base = arm_valid ? arm_base : 0,
    .arm_size = arm_valid ? arm_size : 0,
    .uart_firmware_valid = uart_valid,
    .uart_firmware_hz = uart_valid ? firmware_uart_hz : 0,
    .uart_configured = configured_uart_hz != 0,
    .uart_configured_hz = configured_uart_hz
  };
  recorded = true;
}

const startup_observations_t *startup_observations_get(void) {
  return &observations;
}
