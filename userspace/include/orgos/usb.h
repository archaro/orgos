#pragma once

#include <stdbool.h>
#include <orgos/runtime.h>
#include <usb_abi.h>

typedef struct {
  bool enabled;
  bool pending;
  bool last_result_valid;
  uint32_t attempts;
  uint32_t successes;
  uint32_t failures;
  uint32_t last_result;
} orgos_usb_auto_info_t;

typedef struct {
  orgos_status_t status;
  orgos_usb_auto_info_t info; // All zero/false on error.
} orgos_usb_auto_result_t;

// One read-only IPC call without terminal authority or retries. Malformed
// successful replies return EINVAL. Unfamiliar valid result codes survive.
orgos_usb_auto_result_t orgos_usb_get_auto_status(void);
