#pragma once
#include "usb_enumerate.h"
#include "usb_hub.h"
#include "xhci_transfer.h"
#include "usb_requests.h"
#include "usb_abi.h"

static inline uint64_t code_usb_enum_result_t(usb_enum_result_t value) {
  switch (value) {
    case USB_ENUM_OK: return IPC_USB_ENUM_OK;
    case USB_ENUM_NOT_READY: return IPC_USB_ENUM_NOT_READY;
    case USB_ENUM_ALREADY_ATTEMPTED: return IPC_USB_ENUM_ALREADY_ATTEMPTED;
    case USB_ENUM_PORT_FAILED: return IPC_USB_ENUM_PORT_FAILED;
    case USB_ENUM_DEVICE_NOT_FOUND: return IPC_USB_ENUM_DEVICE_NOT_FOUND;
    case USB_ENUM_UNSUPPORTED_SPEED: return IPC_USB_ENUM_UNSUPPORTED_SPEED;
    case USB_ENUM_RESET_FAILED: return IPC_USB_ENUM_RESET_FAILED;
    case USB_ENUM_SLOT_FAILED: return IPC_USB_ENUM_SLOT_FAILED;
    case USB_ENUM_PREPARE_FAILED: return IPC_USB_ENUM_PREPARE_FAILED;
    case USB_ENUM_ADDRESS_FAILED: return IPC_USB_ENUM_ADDRESS_FAILED;
    case USB_ENUM_DESCRIPTOR_FAILED: return IPC_USB_ENUM_DESCRIPTOR_FAILED;
    case USB_ENUM_MPS_FAILED: return IPC_USB_ENUM_MPS_FAILED;
    case USB_ENUM_CONFIG_FAILED: return IPC_USB_ENUM_CONFIG_FAILED;
    case USB_ENUM_PARSE_FAILED: return IPC_USB_ENUM_PARSE_FAILED;
    case USB_ENUM_SET_CONFIG_FAILED: return IPC_USB_ENUM_SET_CONFIG_FAILED;
    case USB_ENUM_VERIFY_CONFIG_FAILED: return IPC_USB_ENUM_VERIFY_CONFIG_FAILED;
    case USB_ENUM_BULK_CONFIG_FAILED: return IPC_USB_ENUM_BULK_CONFIG_FAILED;
    case USB_ENUM_SET_INTERFACE_FAILED: return IPC_USB_ENUM_SET_INTERFACE_FAILED;
    case USB_ENUM_MIDI_QUIRK_FAILED: return IPC_USB_ENUM_MIDI_QUIRK_FAILED;
    case USB_ENUM_DEBOUNCE_FAILED: return IPC_USB_ENUM_DEBOUNCE_FAILED;
  }
  return UINT64_MAX;
}
static inline uint64_t code_usb_recovery_result_t(usb_recovery_result_t value) {
  switch (value) {
    case USB_RECOVERY_READY: return 0;
    case USB_RECOVERY_READY_EP0_ERROR: return 1;
    case USB_RECOVERY_READY_EP0_LATE_SUCCESS: return 2;
    case USB_RECOVERY_NO_FAILED_DEVICE: return 3;
    case USB_RECOVERY_NO_CONFIRMED_SLOT: return 4;
    case USB_RECOVERY_ADDRESS_UNCONFIRMED: return 5;
    case USB_RECOVERY_BULK_ATTEMPTED: return 6;
    case USB_RECOVERY_ALREADY_QUIESCED: return 7;
    case USB_RECOVERY_EP0_ERROR_COMPLETION: return 8;
    case USB_RECOVERY_EP0_OUTCOME_UNKNOWN: return 9;
    case USB_RECOVERY_EP0_FAULT: return 10;
    case USB_RECOVERY_TRANSFER_BUSY: return 11;
    case USB_RECOVERY_TRANSFER_STATE_UNAVAILABLE: return 12;
  }
  return UINT64_MAX;
}
static inline uint64_t code_usb_enum_stage_t(usb_enum_stage_t value) {
  switch (value) {
    case USB_ENUM_STAGE_NONE: return 0;
    case USB_ENUM_STAGE_DISCOVER: return 1;
    case USB_ENUM_STAGE_ENABLE_SLOT: return 2;
    case USB_ENUM_STAGE_PREPARE: return 3;
    case USB_ENUM_STAGE_ADDRESS: return 4;
    case USB_ENUM_STAGE_DEVICE_DESCRIPTOR: return 5;
    case USB_ENUM_STAGE_CONFIGURATION_DESCRIPTOR: return 6;
    case USB_ENUM_STAGE_SELECT_CONFIGURATION: return 7;
    case USB_ENUM_STAGE_CONFIGURE_BULK: return 8;
    case USB_ENUM_STAGE_MIDI_QUIRK: return 9;
    case USB_ENUM_STAGE_COMPLETE: return 10;
  }
  return UINT64_MAX;
}
static inline uint64_t code_usb_hub_result_t(usb_hub_result_t value) {
  switch (value) {
    case USB_HUB_OK: return 0;
    case USB_HUB_INVALID_PORT: return 1;
    case USB_HUB_NOT_READY: return 2;
    case USB_HUB_TRANSFER_FAILED: return 3;
    case USB_HUB_INVALID_RESPONSE: return 4;
    case USB_HUB_DISCONNECTED: return 5;
    case USB_HUB_NOT_POWERED: return 6;
    case USB_HUB_RESET_TIMEOUT: return 7;
    case USB_HUB_RESET_FAILED: return 8;
    case USB_HUB_DEBOUNCE_TIMEOUT: return 9;
    case USB_HUB_OVERCURRENT: return 10;
  }
  return UINT64_MAX;
}
static inline uint64_t code_xhci_control_result_t(xhci_control_result_t value) {
  switch (value) {
    case XHCI_CONTROL_OK: return 0;
    case XHCI_CONTROL_NOT_READY: return 1;
    case XHCI_CONTROL_ALLOCATION_FAILED: return 2;
    case XHCI_CONTROL_DMA_FAILED: return 3;
    case XHCI_CONTROL_RING_FAILED: return 4;
    case XHCI_CONTROL_EVENT_FAILED: return 5;
    case XHCI_CONTROL_TIMEOUT: return 6;
    case XHCI_CONTROL_TRANSFER_FAILED: return 7;
  }
  return UINT64_MAX;
}
static inline uint64_t ipc_usb_request_operation_code(usb_request_operation_t value) {
  switch (value) {
    case USB_REQUEST_OPERATION_NONE: return 0;
    case USB_REQUEST_ENUMERATION: return IPC_USB_REQUEST_ENUMERATION;
    case USB_REQUEST_RECOVERY: return IPC_USB_REQUEST_RECOVERY;
    case USB_REQUEST_HUB: return IPC_USB_REQUEST_HUB;
    case USB_REQUEST_LIFECYCLE: return IPC_USB_REQUEST_LIFECYCLE;
  }
  return UINT64_MAX;
}
static inline uint64_t ipc_usb_request_state_code(usb_request_state_t value) {
  switch (value) {
    case USB_REQUEST_STATE_NONE: return 0;
    case USB_REQUEST_QUEUED: return IPC_USB_REQUEST_QUEUED;
    case USB_REQUEST_RUNNING: return IPC_USB_REQUEST_RUNNING;
    case USB_REQUEST_COMPLETE: return IPC_USB_REQUEST_COMPLETE;
    case USB_REQUEST_FAILED: return IPC_USB_REQUEST_FAILED;
    case USB_REQUEST_STALE: return IPC_USB_REQUEST_STALE;
    case USB_REQUEST_CANCELLED: return IPC_USB_REQUEST_CANCELLED;
  }
  return UINT64_MAX;
}
static inline uint64_t ipc_usb_request_outcome_code(usb_request_outcome_t value) {
  switch (value) {
    case USB_REQUEST_NONE: return IPC_USB_REQUEST_NONE;
    case USB_REQUEST_SUCCESS: return IPC_USB_REQUEST_SUCCESS;
    case USB_REQUEST_RECORDED: return IPC_USB_REQUEST_RECORDED;
    case USB_REQUEST_NOT_READY: return IPC_USB_REQUEST_NOT_READY;
    case USB_REQUEST_INELIGIBLE: return IPC_USB_REQUEST_INELIGIBLE;
    case USB_REQUEST_GATE_FAILED: return IPC_USB_REQUEST_GATE_FAILED;
    case USB_REQUEST_GATE_CLOSED_UNARMED: return IPC_USB_REQUEST_GATE_CLOSED_UNARMED;
    case USB_REQUEST_LIFECYCLE_ARMED: return IPC_USB_REQUEST_LIFECYCLE_ARMED;
    case USB_REQUEST_REFRESH_FAILED: return IPC_USB_REQUEST_REFRESH_FAILED;
    case USB_REQUEST_TARGET_CHANGED: return IPC_USB_REQUEST_TARGET_CHANGED;
    case USB_REQUEST_AUTHORITY_LOST: return IPC_USB_REQUEST_AUTHORITY_LOST;
    case USB_REQUEST_UNAVAILABLE: return IPC_USB_REQUEST_UNAVAILABLE;
    case USB_REQUEST_ENUMERATION_FAILED: return IPC_USB_REQUEST_ENUMERATION_FAILED;
  }
  return UINT64_MAX;
}
static inline uint64_t ipc_usb_request_admission_code(usb_request_admission_t value) {
  switch (value) {
    case USB_REQUEST_ACCEPTED: return IPC_USB_REQUEST_ACCEPTED;
    case USB_REQUEST_BUSY: return IPC_USB_REQUEST_BUSY;
    case USB_REQUEST_TARGET_STALE: return IPC_USB_REQUEST_TARGET_STALE;
    case USB_REQUEST_REJECTED: return IPC_USB_REQUEST_REJECTED;
    case USB_REQUEST_EXHAUSTED: return IPC_USB_REQUEST_EXHAUSTED;
  }
  return UINT64_MAX;
}
static inline uint64_t ipc_usb_request_ack_code(usb_request_ack_t value) {
  switch (value) {
    case USB_REQUEST_ACK_NEW: return IPC_USB_REQUEST_ACK_NEW;
    case USB_REQUEST_ACK_AGAIN: return IPC_USB_REQUEST_ACK_AGAIN;
    case USB_REQUEST_ACK_BUSY: return IPC_USB_REQUEST_ACK_BUSY;
  }
  return UINT64_MAX;
}
static inline uint64_t ipc_usb_request_subsystem_code(const usb_request_info_t *i) {
  if (!i->owner_entered) return 0;
  switch (i->operation) {
    case USB_REQUEST_ENUMERATION: return (uint32_t)code_usb_enum_result_t(i->result.enumeration);
    case USB_REQUEST_RECOVERY: return (uint32_t)code_usb_recovery_result_t(i->result.recovery);
    case USB_REQUEST_HUB: return (uint32_t)code_usb_hub_result_t(i->result.hub);
    case USB_REQUEST_LIFECYCLE: return i->result.lifecycle_valid ? 0 : UINT32_MAX;
    case USB_REQUEST_OPERATION_NONE: return 0;
  }
  return UINT32_MAX;
}
static inline uint64_t ipc_usb_request_detail_code(const usb_request_info_t *i) {
  return i->operation==USB_REQUEST_HUB ?
      ((uint32_t)code_xhci_control_result_t(i->transfer_result)<<8)|i->completion_code : i->detail;
}
static inline uint64_t ipc_usb_request_progress_code(const usb_request_info_t *i) {
  uint64_t wire=0;
  if (i->progress & USB_REQUEST_GATE_CLOSED) wire|=IPC_USB_REQUEST_GATE_CLOSED;
  if (i->progress & USB_REQUEST_ARMED) wire|=IPC_USB_REQUEST_ARMED;
  if (i->progress & USB_REQUEST_ATTEMPT_RECORDED) wire|=IPC_USB_REQUEST_ATTEMPT_RECORDED;
  if (i->progress & USB_REQUEST_OBSERVATION_VALID) wire|=IPC_USB_REQUEST_OBSERVATION_VALID;
  if (i->progress & USB_REQUEST_SLOT_ATTEMPTED) wire|=IPC_USB_REQUEST_SLOT_ATTEMPTED;
  if (i->progress & USB_REQUEST_SLOT_CONFIRMED) wire|=IPC_USB_REQUEST_SLOT_CONFIRMED;
  if (i->progress & USB_REQUEST_PREPARE_ATTEMPTED) wire|=IPC_USB_REQUEST_PREPARE_ATTEMPTED;
  if (i->progress & USB_REQUEST_ADDRESS_ATTEMPTED) wire|=IPC_USB_REQUEST_ADDRESS_ATTEMPTED;
  if (i->progress & USB_REQUEST_BULK_ATTEMPTED) wire|=IPC_USB_REQUEST_BULK_ATTEMPTED;
  if (i->progress & USB_REQUEST_EP0_FAILED) wire|=IPC_USB_REQUEST_EP0_FAILED;
  uint64_t stage=code_usb_enum_stage_t(i->stage);
  if (i->operation==USB_REQUEST_ENUMERATION && stage<=10)
    wire|=stage<<IPC_USB_REQUEST_STAGE_SHIFT;
  return wire;
}
