#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "development_config.h"

typedef enum {
  USB_LIFECYCLE_IDLE,
  USB_LIFECYCLE_RECONCILE_IN,
  USB_LIFECYCLE_STOP_OUT,
  USB_LIFECYCLE_STOP_IN,
  USB_LIFECYCLE_DISABLE,
  USB_LIFECYCLE_RETIRE_IN,
  USB_LIFECYCLE_CLEANUP,
  USB_LIFECYCLE_DETACH,
  USB_LIFECYCLE_RECYCLE,
  USB_LIFECYCLE_REARM,
  USB_LIFECYCLE_BLOCKED
} usb_lifecycle_action_t;

typedef struct {
  usb_lifecycle_action_t next;
  uint32_t generation;
  uint8_t slot_id;
  uint8_t waiters;
  bool quiesced;
  bool slot_disabled;
  bool cleaned;
  bool in_started;
  bool in_pending;
  bool in_completed;
} usb_lifecycle_info_t;

// Inspect the lifecycle of a specific device incarnation
bool usb_lifecycle_inspect_generation(
    uint32_t generation, usb_lifecycle_info_t *info);

typedef enum {
  USB_LIFECYCLE_RUN_DISARMED,
  USB_LIFECYCLE_RUN_ARMED,
  USB_LIFECYCLE_RUN_COMPLETE,
  USB_LIFECYCLE_RUN_FAILED
} usb_lifecycle_run_state_t;

typedef enum {
  USB_LIFECYCLE_FAULT_NONE,
  USB_LIFECYCLE_FAULT_INSPECTION,
  USB_LIFECYCLE_FAULT_GENERATION,
  USB_LIFECYCLE_FAULT_BLOCKED,
  USB_LIFECYCLE_FAULT_OPERATION,
  USB_LIFECYCLE_FAULT_XHCI_SERVICE,
  USB_LIFECYCLE_FAULT_ROOT_PORT,
  USB_LIFECYCLE_FAULT_HUB
} usb_lifecycle_fault_t;

typedef struct {
  usb_lifecycle_run_state_t state;
  usb_lifecycle_action_t last_action;
  uint32_t generation;
  uint32_t steps;
  uint32_t last_result;
  bool last_succeeded;
  usb_lifecycle_fault_t fault;
  uint8_t slot_id;
  uint8_t command_result;
  uint8_t completion_code;
  uint32_t observed_generation;
} usb_lifecycle_run_info_t;

// Arm lifecycle teardown for a specific device
// incarnation.
//
// Independent generations may own separate
// executors. Hardware operations remain serial.
bool usb_lifecycle_arm_generation(uint32_t generation);

// Read-only inspection of a lifecycle executor
// belonging to a specific device incarnation.
bool usb_lifecycle_get_run_info_generation(
    uint32_t generation, usb_lifecycle_run_info_t *info);

// Foreground owner entry points. One selected operation per service call.
// A nonzero return reports completed rearm of that original generation;
// the caller owns enumeration reconsideration at its existing service point.
void usb_lifecycle_auto_arm(void);
uint32_t usb_lifecycle_service(void);
void usb_lifecycle_fail(usb_lifecycle_fault_t fault);
bool usb_lifecycle_blocks_enumeration(void);

#if ORGOS_DEVELOPMENT
bool usb_lifecycle_fault_selftest(void);
bool usb_lifecycle_disable_fault_selftest(void);
#endif
