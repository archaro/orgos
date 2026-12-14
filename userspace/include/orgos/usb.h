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

// One canonical SET request, requiring an independent live USB policy grant.
// Success applies persistent policy, not hardware completion. No retries.
// EINVAL from a malformed successful reply can follow an applied change;
// an error is not a general rollback or unchanged-policy guarantee.
orgos_status_t orgos_usb_set_auto_enabled(bool enabled);
