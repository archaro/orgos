#include "ipc_internal.h"
#include "ipc_application.h"
#include "observation_wire.h"
#include "memory_observation_authority.h"
#include "syscall_abi.h"
#include "usb_enumerate.h"
#include "usb.h"
#include "usb_hub.h"
#include "usb_midi_rx.h"
#include "midi_input.h"
#include "midi_output.h"
#include "xhci.h"
#include "xhci_transfer.h"
#include "pcie.h"

_Static_assert(USB_MANAGED_DEVICE_CAPACITY == 4 && USB_CHANGE_HISTORY_CAPACITY == 16 &&
    MIDI_INPUT_MAX_CABLES == 16 && USB_MIDI_MAX_CABLES == 16, "Observation capacities");
_Static_assert(MIDI_INPUT_QUEUE_CAPACITY == 64 &&
    MIDI_OUTPUT_QUEUE_CAPACITY == 64 && USB_MIDI_RX_QUEUE_CAPACITY == 64 &&
    XHCI_BULK_IN_QUEUE_CAPACITY == 16, "Observation queue bounds");
#include "usb_abi.h"
static uint64_t code_usb_speed_t(usb_speed_t value) {
  switch (value) {
    case USB_SPEED_UNKNOWN: return 0;
    case USB_SPEED_FULL: return 1;
    case USB_SPEED_LOW: return 2;
    case USB_SPEED_HIGH: return 3;
    case USB_SPEED_SUPER: return 4;
    case USB_SPEED_SUPER_PLUS: return 5;
  }
  return UINT64_MAX;
}
static uint64_t code_usb_device_state_t(usb_device_state_t value) {
  switch (value) {
    case USB_DEVICE_DETACHED: return 0;
    case USB_DEVICE_DETECTED: return 1;
    case USB_DEVICE_ENUMERATING: return 2;
    case USB_DEVICE_CONFIGURED: return 3;
    case USB_DEVICE_ACTIVE: return 4;
    case USB_DEVICE_DISCONNECTING: return 5;
    case USB_DEVICE_FAILED: return 6;
  }
  return UINT64_MAX;
}
static uint64_t code_usb_enum_result_t(usb_enum_result_t value) {
  switch (value) {
    case USB_ENUM_OK: return 0;
    case USB_ENUM_NOT_READY: return 1;
    case USB_ENUM_ALREADY_ATTEMPTED: return 2;
    case USB_ENUM_PORT_FAILED: return 6;
    case USB_ENUM_DEVICE_NOT_FOUND: return 7;
    case USB_ENUM_UNSUPPORTED_SPEED: return 9;
    case USB_ENUM_RESET_FAILED: return 10;
    case USB_ENUM_SLOT_FAILED: return 11;
    case USB_ENUM_PREPARE_FAILED: return 12;
    case USB_ENUM_ADDRESS_FAILED: return 13;
    case USB_ENUM_DESCRIPTOR_FAILED: return 14;
    case USB_ENUM_MPS_FAILED: return 15;
    case USB_ENUM_CONFIG_FAILED: return 16;
    case USB_ENUM_PARSE_FAILED: return 17;
    case USB_ENUM_SET_CONFIG_FAILED: return 18;
    case USB_ENUM_VERIFY_CONFIG_FAILED: return 19;
    case USB_ENUM_BULK_CONFIG_FAILED: return 20;
    case USB_ENUM_SET_INTERFACE_FAILED: return 21;
    case USB_ENUM_MIDI_QUIRK_FAILED: return 22;
    case USB_ENUM_DEBOUNCE_FAILED: return 23;
  }
  return UINT64_MAX;
}
static uint64_t code_usb_enum_stage_t(usb_enum_stage_t value) {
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
static uint64_t code_xhci_control_result_t(xhci_control_result_t value) {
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
static uint64_t code_xhci_hub_notify_state_t(xhci_hub_notify_state_t value) {
  switch (value) {
    case XHCI_HUB_NOTIFY_IDLE: return 0;
    case XHCI_HUB_NOTIFY_PENDING: return 1;
    case XHCI_HUB_NOTIFY_COMPLETE: return 2;
    case XHCI_HUB_NOTIFY_FAILED: return 3;
  }
  return UINT64_MAX;
}
static uint64_t code_xhci_bulk_in_arm_result_t(xhci_bulk_in_arm_result_t value) {
  switch (value) {
    case XHCI_BULK_IN_ARM_OK: return 0;
    case XHCI_BULK_IN_ARM_NOT_READY: return 1;
    case XHCI_BULK_IN_ARM_ALREADY_STARTED: return 2;
    case XHCI_BULK_IN_ARM_ALLOCATION_FAILED: return 3;
    case XHCI_BULK_IN_ARM_DMA_FAILED: return 4;
    case XHCI_BULK_IN_ARM_RING_FAILED: return 5;
    case XHCI_BULK_IN_ARM_WAITER_FAILED: return 6;
  }
  return UINT64_MAX;
}
static uint64_t code_usb_enum_port_result_t(usb_enum_port_result_t value) {
  switch (value) {
    case USB_ENUM_PORT_ELIGIBLE: return 0;
    case USB_ENUM_PORT_SERVICE_FAILED: return 1;
    case USB_ENUM_PORT_HUB_FAILED: return 2;
    case USB_ENUM_PORT_HUB_NOT_READY: return 3;
    case USB_ENUM_PORT_INVALID: return 4;
    case USB_ENUM_PORT_STATUS_FAILED: return 5;
    case USB_ENUM_PORT_CHANGE_PENDING: return 6;
    case USB_ENUM_PORT_DISCONNECTED: return 7;
    case USB_ENUM_PORT_NOT_POWERED: return 8;
    case USB_ENUM_PORT_OVERCURRENT: return 9;
    case USB_ENUM_PORT_RESETTING: return 10;
    case USB_ENUM_PORT_AMBIGUOUS: return 11;
    case USB_ENUM_PORT_ALREADY_ATTEMPTED: return 12;
    case USB_ENUM_PORT_DEVICE_OWNED: return 13;
    case USB_ENUM_PORT_UNSAFE_HISTORY: return 14;
    case USB_ENUM_PORT_XHCI_OWNED: return 15;
    case USB_ENUM_PORT_XHCI_UNCERTAIN: return 16;
  }
  return UINT64_MAX;
}
static uint64_t code_usb_recovery_result_t(usb_recovery_result_t value) {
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
static uint64_t code_usb_lifecycle_action_t(usb_lifecycle_action_t value) {
  switch (value) {
    case USB_LIFECYCLE_IDLE: return 0;
    case USB_LIFECYCLE_RECONCILE_IN: return 1;
    case USB_LIFECYCLE_STOP_OUT: return 2;
    case USB_LIFECYCLE_STOP_IN: return 3;
    case USB_LIFECYCLE_DISABLE: return 4;
    case USB_LIFECYCLE_RETIRE_IN: return 5;
    case USB_LIFECYCLE_CLEANUP: return 6;
    case USB_LIFECYCLE_DETACH: return 7;
    case USB_LIFECYCLE_RECYCLE: return 8;
    case USB_LIFECYCLE_REARM: return 9;
    case USB_LIFECYCLE_BLOCKED: return 10;
  }
  return UINT64_MAX;
}
static uint64_t code_usb_lifecycle_run_state_t(usb_lifecycle_run_state_t value) {
  switch (value) {
    case USB_LIFECYCLE_RUN_DISARMED: return 0;
    case USB_LIFECYCLE_RUN_ARMED: return 1;
    case USB_LIFECYCLE_RUN_COMPLETE: return 2;
    case USB_LIFECYCLE_RUN_FAILED: return 3;
  }
  return UINT64_MAX;
}
static uint64_t code_usb_lifecycle_fault_t(usb_lifecycle_fault_t value) {
  switch (value) {
    case USB_LIFECYCLE_FAULT_NONE: return 0;
    case USB_LIFECYCLE_FAULT_INSPECTION: return 1;
    case USB_LIFECYCLE_FAULT_GENERATION: return 2;
    case USB_LIFECYCLE_FAULT_BLOCKED: return 3;
    case USB_LIFECYCLE_FAULT_OPERATION: return 4;
    case USB_LIFECYCLE_FAULT_XHCI_SERVICE: return 5;
    case USB_LIFECYCLE_FAULT_ROOT_PORT: return 6;
    case USB_LIFECYCLE_FAULT_HUB: return 7;
  }
  return UINT64_MAX;
}
static bool slot_matches(const usb_device_t *d) {
  usb_device_t owner;
  return d->slot_id && usb_get_device_by_slot(d->slot_id, &owner) &&
      owner.generation == d->generation && owner.root_port == d->root_port &&
      owner.parent_slot == d->parent_slot && owner.parent_port == d->parent_port;
}
static bool shape(uint64_t op, size_t *length, size_t *size, bool *restricted,
    unsigned int *kind, const uint64_t **limits) {
  switch (op) {
    case IPC_USB_HUB_TOPOLOGY: {
      static const uint64_t bounds[] = {255, 255, 127, 255, 255, 1};
      *length = 0; *size = IPC_USB_HUB_TOPOLOGY_SIZE;
      *restricted = false; *kind = 0; *limits = bounds; return true;
    }
    case IPC_USB_CONTROLLER: {
      static const uint64_t bounds[] = {
      65535, 255, 65535, 255, 255, 1, 1, 1, 1, 1};
      *length = 0;*size = IPC_USB_CONTROLLER_SIZE;
      *restricted = false;*kind = 0;*limits = bounds;return true;
    }
    case IPC_USB_CONTROLLER_RAW: {
      static const uint64_t bounds[] = {
      65535, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX,
      UINT32_MAX, UINT64_MAX, UINT64_MAX, UINT32_MAX};
      *length = 0;*size = IPC_USB_CONTROLLER_RAW_SIZE;
      *restricted = true;*kind = 0;*limits = bounds;return true;
    }
    case IPC_USB_EVENTS: {
      static const uint64_t bounds[] = {
      UINT32_MAX, 255, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX,
      UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX,
      UINT32_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX, UINT32_MAX,
      UINT32_MAX, UINT32_MAX, 1};
      *length = 0;*size = IPC_USB_EVENTS_SIZE;
      *restricted = false;*kind = 0;*limits = bounds;return true;
    }
    case IPC_USB_EVENT_RAW: {
      static const uint64_t bounds[] = {
      UINT32_MAX, UINT32_MAX, UINT64_MAX, UINT32_MAX, UINT32_MAX,
      UINT32_MAX, 255};
      *length = 0;*size = IPC_USB_EVENT_RAW_SIZE;
      *restricted = true;*kind = 0;*limits = bounds;return true;
    }
    case IPC_USB_PROTOCOL: {
      static const uint64_t bounds[] = {
      255, 255, 255, UINT32_MAX, 255, 255, 31, 15};
      *length = 8;*size = IPC_USB_PROTOCOL_SIZE;
      *restricted = false;*kind = 1;*limits = bounds;return true;
    }
    case IPC_USB_ROOT_PORT: {
      static const uint64_t bounds[] = {
      254, 255, 15, 15, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
      *length = 8;*size = IPC_USB_ROOT_PORT_SIZE;
      *restricted = false;*kind = 1;*limits = bounds;return true;
    }
    case IPC_USB_ROOT_PORT_RAW: {
      static const uint64_t bounds[] = {254, 255, UINT32_MAX};
      *length = 8;*size = IPC_USB_ROOT_PORT_RAW_SIZE;
      *restricted = true;*kind = 1;*limits = bounds;return true;
    }
    case IPC_USB_DEVICE: {
      static const uint64_t bounds[] = {
      3, UINT64_MAX, UINT32_MAX, 255, 255, 255, 255, 127, 65535, 65535, 5,
      6, 1, 1};
      *length = 8;*size = IPC_USB_DEVICE_SIZE;
      *restricted = false;*kind = 1;*limits = bounds;return true;
    }
    case IPC_USB_ENUMERATION: {
      static const uint64_t bounds[] = {3, UINT64_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, 255, 255, 255, 255, 127, 65535, 65535, UINT32_MAX, 65535, 10, 1, 1, 1, 1, 1, 1, 7};
      *length = 16;*size = IPC_USB_ENUMERATION_SIZE;
      *restricted = true;*kind = 2;*limits = bounds;return true;
    }
    case IPC_USB_ENUMERATION_MIDI: {
      static const uint64_t bounds[] = {
      3, UINT64_MAX, UINT32_MAX, 255, 255, 255, 255, 255, 16, 16, 65535,
      65535, 1, 1, 1};
      *length = 16;*size = IPC_USB_ENUMERATION_MIDI_SIZE;
      *restricted = true;*kind = 2;*limits = bounds;return true;
    }
    case IPC_USB_HUB_NOTIFICATION: {
      static const uint64_t bounds[] = {
      3, 255, 31, 255, 255, 65535, UINT64_MAX, UINT32_MAX, UINT32_MAX};
      *length = 0;*size = IPC_USB_HUB_NOTIFICATION_SIZE;
      *restricted = true;*kind = 0;*limits = bounds;return true;
    }
    case IPC_USB_HUB_CACHED: {
      static const uint64_t bounds[] = {
      3, 4, UINT64_MAX, UINT64_MAX, UINT32_MAX, 65535, 65535};
      *length = 8;*size = IPC_USB_HUB_CACHED_SIZE;
      *restricted = true;*kind = 1;*limits = bounds;return true;
    }
    case IPC_USB_HISTORY: {
      static const uint64_t bounds[] = {
      UINT64_MAX, UINT64_MAX, 16, UINT64_MAX, 1, UINT32_MAX, UINT32_MAX,
      UINT32_MAX, UINT32_MAX, UINT32_MAX, 16, 255, 1};
      *length = 0;*size = IPC_USB_HISTORY_SIZE;
      *restricted = false;*kind = 0;*limits = bounds;return true;
    }
    case IPC_USB_HISTORY_RECORD: {
      static const uint64_t bounds[] = {
      UINT64_MAX, UINT64_MAX, UINT32_MAX, 255, 65535, 65535};
      *length = 8;*size = IPC_USB_HISTORY_RECORD_SIZE;
      *restricted = true;*kind = 4;*limits = bounds;return true;
    }
    case IPC_USB_RESOURCES: {
      static const uint64_t bounds[] = {
      UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX,
      UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX,
      UINT32_MAX, 1, 1, 1, 1};
      *length = 0;*size = IPC_USB_RESOURCES_SIZE;
      *restricted = false;*kind = 0;*limits = bounds;return true;
    }
    case IPC_USB_RESOURCE_DETAIL: {
      static const uint64_t bounds[] = {
      UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX,
      UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX};
      *length = 0;*size = IPC_USB_RESOURCE_DETAIL_SIZE;
      *restricted = true;*kind = 0;*limits = bounds;return true;
    }
    case IPC_USB_TRANSFERS: {
      static const uint64_t bounds[] = {
      UINT32_MAX, 255, 255, 1, 1, 1, 1, 1, 255, 1, UINT32_MAX, 1, 7, 1, 1,
      1, 1, 1, 1, 255, 1, 7, 7};
      *length = 8;*size = IPC_USB_TRANSFERS_SIZE;
      *restricted = true;*kind = 3;*limits = bounds;return true;
    }
    case IPC_USB_MIDI_IN_TRANSPORT: {
      static const uint64_t bounds[] = {UINT32_MAX, 255, 1, 1, 1, 16, 16, UINT32_MAX, UINT32_MAX, UINT64_MAX, UINT64_MAX, 255, 6};
      *length = 8;*size = IPC_USB_MIDI_IN_TRANSPORT_SIZE;
      *restricted = true;*kind = 3;*limits = bounds;return true;
    }
    case IPC_USB_AUTO_PORTS: {
      static const uint64_t bounds[] = {
      65535, 4, 1, UINT64_MAX, 65535, 4, 65535, 65535, 4, UINT32_MAX,
      UINT32_MAX, 1, 1};
      *length = 0;*size = IPC_USB_AUTO_PORTS_SIZE;
      *restricted = true;*kind = 0;*limits = bounds;return true;
    }
    case IPC_USB_AUTO_PORT: {
      static const uint64_t bounds[] = {
      3, 4, 1, UINT32_MAX, 1, UINT32_MAX, UINT64_MAX, 16, 65535, 65535,
      UINT32_MAX, 255};
      *length = 8;*size = IPC_USB_AUTO_PORT_SIZE;
      *restricted = true;*kind = 1;*limits = bounds;return true;
    }
    case IPC_USB_RECOVERY: {
      static const uint64_t bounds[] = {UINT32_MAX, 12, 255, 1, 1, 255, 1, 7, UINT32_MAX};
      *length = 8;*size = IPC_USB_RECOVERY_SIZE;
      *restricted = true;*kind = 3;*limits = bounds;return true;
    }
    case IPC_USB_LIFECYCLE: {
      static const uint64_t bounds[] = {UINT32_MAX, 10, 255, 255, 1, 1, 1, 1, 1, 1, 1, 3, 10, UINT32_MAX, UINT32_MAX, 1, 7, 255, 255, 255, UINT32_MAX};
      *length = 8;*size = IPC_USB_LIFECYCLE_SIZE;
      *restricted = true;*kind = 3;*limits = bounds;return true;
    }
  }
  return false;
}
static uint32_t observe(uint64_t operation, uint32_t index, uint64_t identity,
    const usb_device_t *device, uint64_t *v) {
  switch (operation) {
    case IPC_USB_HUB_TOPOLOGY: {
      usb_init_info_t root;
      usb_hub_init_info_t hub;
      if (!usb_get_init_info(&root) || root.result != USB_INIT_OK ||
          !root.root_port || !root.slot_id || !root.address ||
          !usb_hub_get_init_info(&hub) || hub.result != USB_HUB_INIT_OK)
        return OBS_UNAVAILABLE;
      v[0] = root.root_port;
      v[1] = root.slot_id;
      v[2] = root.address;
      v[3] = root.speed;
      v[4] = hub.ports;
      v[5] = usb_service_available();
      return OBS_PRESENT;
    }
    case IPC_USB_CONTROLLER: {
      xhci_info_t i; xhci_state_t s; uint16_t command;
      if (!pcie_xhci_ready() || !xhci_probe(&i) || !xhci_get_state(&s) ||
          !pcie_xhci_get_command(&command)) return OBS_UNAVAILABLE;
      v[0] = i.version; // version
      v[1] = i.max_slots; // max_slots
      v[2] = i.max_interrupters; // max_interrupters
      v[3] = i.max_ports; // max_ports
      v[4] = i.capability_length; // capability_bytes
      v[5] = !!(command&2); // memory_decode
      v[6] = !!(command&4); // bus_master
      v[7] = !!(s.status&1); // halted
      v[8] = !!(s.status&(1U<<11)); // not_ready
      v[9] = !!(s.hccparams1&1); // address_64bit
      return OBS_PRESENT;
    }
    case IPC_USB_CONTROLLER_RAW: {
      xhci_info_t i; xhci_state_t s; uint16_t command;
      if (!pcie_xhci_ready() || !xhci_probe(&i) || !xhci_get_state(&s) ||
          !pcie_xhci_get_command(&command)) return OBS_UNAVAILABLE;
      v[0] = command; // pci_command
      v[1] = i.runtime_offset; // runtime_offset
      v[2] = i.doorbell_offset; // doorbell_offset
      v[3] = s.command; // command
      v[4] = s.status; // status
      v[5] = s.pagesize; // pagesize
      v[6] = s.config; // config
      v[7] = s.command_ring; // command_ring
      v[8] = s.dcbaa; // dcbaa
      v[9] = s.hccparams1; // hccparams1
      return OBS_PRESENT;
    }
    case IPC_USB_EVENTS: {
      xhci_event_stats_t i; usb_port_monitor_info_t p;
      if (!xhci_event_get_stats(&i) || !usb_get_port_monitor_info(&p))
        return OBS_UNAVAILABLE;
      v[0] = i.port_changes; // port_changes
      v[1] = i.last_port; // last_port
      v[2] = i.command_events; // command_events
      v[3] = i.transfer_events; // transfer_events
      v[4] = i.read_errors; // read_errors
      v[5] = i.unhandled_events; // unhandled_events
      v[6] = i.unsupported_events; // unsupported_events
      v[7] = i.unmatched_events; // unmatched_events
      v[8] = i.duplicate_events; // duplicate_events
      v[9] = i.port_queue_depth; // port_queue_depth
      v[10] = i.port_queue_peak; // port_queue_peak
      v[11] = i.port_queue_overflows; // port_queue_overflows
      v[12] = i.service_calls; // service_calls
      v[13] = i.service_events; // service_events
      v[14] = i.sync_in_services; // sync_in_services
      v[15] = i.service_failures; // service_failures
      v[16] = p.processed; // processed
      v[17] = p.failures; // failures
      v[18] = p.root_fault; // root_fault
      return OBS_PRESENT;
    }
    case IPC_USB_EVENT_RAW: {
      xhci_event_stats_t i; usb_port_monitor_info_t p;
      if (!xhci_event_get_stats(&i) || !usb_get_port_monitor_info(&p))
        return OBS_UNAVAILABLE;
      v[0] = i.last_status; // last_status
      v[1] = i.last_control; // last_control
      v[2] = i.last_unhandled_parameter; // unhandled_parameter
      v[3] = i.last_unhandled_status; // unhandled_status
      v[4] = i.last_unhandled_control; // unhandled_control
      v[5] = p.last_portsc; // last_portsc
      v[6] = p.last_completion_code; // last_completion
      return OBS_PRESENT;
    }
    case IPC_USB_PROTOCOL: {
      xhci_protocol_t i; bool found;
      if (!xhci_protocol_get(index, &i, &found)) return OBS_UNAVAILABLE;
      if (!found) return OBS_END;
      v[0] = index; // index
      v[1] = i.major; // major
      v[2] = i.minor; // minor
      v[3] = i.name; // name
      v[4] = i.first_port; // first_port
      v[5] = i.port_count; // port_count
      v[6] = i.slot_type; // slot_type
      v[7] = i.speed_id_count; // speed_ids
      return OBS_PRESENT;
    }
    case IPC_USB_ROOT_PORT: {
      uint8_t count; xhci_port_t i;
      if (!xhci_port_count(&count)) return OBS_UNAVAILABLE;
      if (index == count) return OBS_END;
      if (!xhci_port_read((uint8_t)(index+1), &i)) return OBS_UNAVAILABLE;
      v[0] = index; // index
      v[1] = i.number; // port
      v[2] = i.speed; // speed
      v[3] = i.link_state; // link
      v[4] = i.connected; // connected
      v[5] = i.enabled; // enabled
      v[6] = i.overcurrent; // overcurrent
      v[7] = i.resetting; // resetting
      v[8] = i.powered; // powered
      v[9] = i.connect_change; // connect_change
      v[10] = i.enable_change; // enable_change
      v[11] = i.warm_reset_change; // warm_reset_change
      v[12] = i.overcurrent_change; // overcurrent_change
      v[13] = i.reset_change; // reset_change
      v[14] = i.link_change; // link_change
      v[15] = i.config_error_change; // config_error_change
      return OBS_PRESENT;
    }
    case IPC_USB_ROOT_PORT_RAW: {
      uint8_t count; xhci_port_t i;
      if (!xhci_port_count(&count)) return OBS_UNAVAILABLE;
      if (index == count) return OBS_END;
      if (!xhci_port_read((uint8_t)(index+1), &i)) return OBS_UNAVAILABLE;
      v[0] = index; // index
      v[1] = i.number; // port
      v[2] = i.portsc; // portsc
      return OBS_PRESENT;
    }
    case IPC_USB_DEVICE: {
      if (index == USB_MANAGED_DEVICE_CAPACITY) return OBS_END;
      usb_device_t d; uint64_t incarnation; usb_enum_info_t e;
      if (!usb_get_device_at(index, &d) || !usb_managed_record_identity(index, &incarnation))
        return OBS_ABSENT;
      bool attempted = usb_get_enumeration_at(index, &e);
      v[0] = index; // index
      v[1] = incarnation; // incarnation
      v[2] = d.generation; // generation
      v[3] = d.root_port; // root_port
      v[4] = d.parent_slot; // parent_slot
      v[5] = d.parent_port; // parent_port
      v[6] = d.slot_id; // slot
      v[7] = d.address; // address
      v[8] = d.vendor_id; // vendor
      v[9] = d.product_id; // product
      v[10] = code_usb_speed_t(d.speed); // speed
      v[11] = code_usb_device_state_t(d.state); // state
      v[12] = attempted; // attempted
      v[13] = attempted && e.result == USB_ENUM_OK; // enumerated
      return OBS_PRESENT;
    }
    case IPC_USB_ENUMERATION: {
      usb_enum_info_t i;
      if (!usb_get_enumeration_at(index, &i)) return OBS_ABSENT;
      v[0] = index; // index
      v[1] = identity; // incarnation
      v[2] = device->generation; // generation
      v[3] = code_usb_enum_result_t(i.result); // result
      v[4] = i.detail; // detail
      v[5] = i.hub_ports; // hub_ports
      v[6] = i.hub_port; // hub_port
      v[7] = i.speed; // speed
      v[8] = i.slot_id; // slot
      v[9] = i.address; // address
      v[10] = i.vendor_id; // vendor
      v[11] = i.product_id; // product
      v[12] = i.quirks; // quirks
      v[13] = i.configuration_length; // config_length
      v[14] = code_usb_enum_stage_t(i.stage); // stage
      v[15] = i.slot_attempted; // slot_attempted
      v[16] = i.slot_confirmed; // slot_confirmed
      v[17] = i.prepare_attempted; // prepare_attempted
      v[18] = i.address_attempted; // address_attempted
      v[19] = i.bulk_attempted; // bulk_attempted
      v[20] = i.ep0_operation_failed; // ep0_failed
      v[21] = code_xhci_control_result_t(i.ep0_result); // ep0_result
      return OBS_PRESENT;
    }
    case IPC_USB_ENUMERATION_MIDI: {
      usb_enum_info_t i;
      if (!usb_get_enumeration_at(index, &i)) return OBS_ABSENT;
      v[0] = index; // index
      v[1] = identity; // incarnation
      v[2] = device->generation; // generation
      v[3] = i.midi.configuration; // configuration
      v[4] = i.midi.midi_interface; // interface
      v[5] = i.midi.midi_alternate; // alternate
      v[6] = i.midi.bulk_in; // bulk_in
      v[7] = i.midi.bulk_out; // bulk_out
      v[8] = i.midi.bulk_in_jacks; // in_cables
      v[9] = i.midi.bulk_out_jacks; // out_cables
      v[10] = i.midi.bulk_in_mps; // in_mps
      v[11] = i.midi.bulk_out_mps; // out_mps
      v[12] = i.midi.midi_found; // midi_found
      v[13] = i.midi.in_found; // in_found
      v[14] = i.midi.out_found; // out_found
      return OBS_PRESENT;
    }
    case IPC_USB_HUB_NOTIFICATION: {
      xhci_hub_notify_info_t i;
      if (!xhci_hub_notify_get_info(&i)) return OBS_ABSENT;
      v[0] = code_xhci_hub_notify_state_t(i.state); // state
      v[1] = i.slot_id; // slot
      v[2] = i.endpoint_id; // endpoint
      v[3] = i.completion_code; // completion
      v[4] = i.length; // length
      v[5] = i.changes; // changes
      v[6] = i.transfer_trb; // transfer_trb
      v[7] = i.notifications; // notifications
      v[8] = i.ring_wraps; // ring_wraps
      return OBS_PRESENT;
    }
    case IPC_USB_HUB_CACHED: {
      usb_history_record_t i;
      if (!usb_cached_hub_port_get((uint8_t)(index+1), &i)) return OBS_ABSENT;
      v[0] = index; // index
      v[1] = i.port; // port
      v[2] = i.sequence; // sequence
      v[3] = i.observed_us; // observed_us
      v[4] = i.epoch; // epoch
      v[5] = i.status; // status
      v[6] = i.change; // change
      return OBS_PRESENT;
    }
    case IPC_USB_HISTORY: {
      usb_history_info_t i;usb_history_get_info(&i);
      usb_change_stats_t c; if (!usb_change_get_stats(&c)) return OBS_UNAVAILABLE;
      v[0] = i.oldest; // oldest
      v[1] = i.latest; // latest
      v[2] = i.retained; // retained
      v[3] = i.displaced; // displaced
      v[4] = i.exhausted; // exhausted
      v[5] = c.recorded; // recorded
      v[6] = c.consumed; // consumed
      v[7] = c.dropped; // dropped
      v[8] = c.acknowledgements; // acknowledgements
      v[9] = c.errors; // errors
      v[10] = c.queued; // queued
      v[11] = c.last_error_port; // last_error_port
      v[12] = c.failed; // failed
      return OBS_PRESENT;
    }
    case IPC_USB_HISTORY_RECORD: {
      usb_history_record_t i;
      usb_history_result_t r = usb_history_inspect(identity, &i);
      if (r == USB_HISTORY_FUTURE) return OBS_FUTURE;
      if (r != USB_HISTORY_PRESENT) return OBS_LOST;
      v[0] = i.sequence; // sequence
      v[1] = i.observed_us; // observed_us
      v[2] = i.epoch; // epoch
      v[3] = i.port; // port
      v[4] = i.status; // status
      v[5] = i.change; // change
      return OBS_PRESENT;
    }
    case IPC_USB_RESOURCES: {
      xhci_resource_info_t i; if (!xhci_resource_get_info(&i)) return OBS_UNAVAILABLE;
      v[0] = i.downstream_capacity; // downstream_capacity
      v[1] = i.downstream_free; // downstream_free
      v[2] = i.downstream_owned; // downstream_owned
      v[3] = i.assigned_slots; // assigned_slots
      v[4] = i.pending_slots; // pending_slots
      v[5] = i.controller_dma_pages; // controller_pages
      v[6] = i.hub_dma_pages; // hub_pages
      v[7] = i.downstream_dma_pages; // downstream_pages
      v[8] = i.waiter_capacity; // waiter_capacity
      v[9] = i.active_waiters; // active_waiters
      v[10] = i.completed_waiters; // completed_waiters
      v[11] = i.controller_running; // controller_running
      v[12] = i.command_outstanding; // command_outstanding
      v[13] = i.command_ring_failed; // command_ring_failed
      v[14] = i.dispatch_failed; // dispatch_failed
      return OBS_PRESENT;
    }
    case IPC_USB_RESOURCE_DETAIL: {
      xhci_resource_info_t i; if (!xhci_resource_get_info(&i)) return OBS_UNAVAILABLE;
      v[0] = i.command_waiters; // command_waiters
      v[1] = i.hub_waiters; // hub_waiters
      v[2] = i.downstream_waiters; // downstream_waiters
      v[3] = i.orphan_waiters; // orphan_waiters
      v[4] = i.waiter_high_water; // waiter_high_water
      v[5] = i.command_waiter_reserve; // command_reserve
      v[6] = i.waiter_capacity_rejections; // capacity_rejections
      v[7] = i.waiter_duplicate_rejections; // duplicate_rejections
      v[8] = i.waiter_invalid_rejections; // invalid_rejections
      return OBS_PRESENT;
    }
    case IPC_USB_TRANSFERS: {
      if (!slot_matches(device)) return OBS_ABSENT;
      xhci_downstream_transfer_state_t i;
      if (!xhci_downstream_transfer_state(device->slot_id, &i) ||
          i.slot_id != device->slot_id) return OBS_UNAVAILABLE;
      v[0] = device->generation; // generation
      v[1] = i.slot_id; // slot
      v[2] = i.active_waiters; // active_waiters
      v[3] = i.quiesced; // quiesced
      v[4] = i.ep0_active; // ep0_active
      v[5] = i.ep0_failed; // ep0_failed
      v[6] = i.ep0_submitted; // ep0_submitted
      v[7] = i.ep0_completion_seen; // ep0_complete
      v[8] = i.ep0_completion_code; // ep0_code
      v[9] = i.ep0_uncertain; // ep0_uncertain
      v[10] = i.ep0_late_completions; // ep0_late
      v[11] = i.ep0_state_valid; // ep0_state_valid
      v[12] = i.ep0_state_valid?i.ep0_state:0; // ep0_state
      v[13] = i.bulk_out_active; // out_active
      v[14] = i.bulk_out_waiter_pending; // out_waiter_pending
      v[15] = i.bulk_in_started; // in_started
      v[16] = i.bulk_in_pending; // in_pending
      v[17] = i.bulk_in_completed; // in_completed
      v[18] = i.bulk_in_failed; // in_failed
      v[19] = i.bulk_in_completion_code; // in_code
      v[20] = i.endpoint_states_valid; // endpoint_states_valid
      v[21] = i.endpoint_states_valid?i.bulk_in_ep_state:0; // in_state
      v[22] = i.endpoint_states_valid?i.bulk_out_ep_state:0; // out_state
      return OBS_PRESENT;
    }
    case IPC_USB_MIDI_IN_TRANSPORT: {
      if (!slot_matches(device)) return OBS_ABSENT;
      xhci_bulk_in_stream_stats_t i;
      if (!xhci_bulk_in_stream_get_stats(device->slot_id, &i)) return OBS_ABSENT;
      v[0] = device->generation; // generation
      v[1] = device->slot_id; // slot
      v[2] = i.started; // started
      v[3] = i.failed; // failed
      v[4] = i.paused; // paused
      v[5] = i.queue_depth; // queue_depth
      v[6] = i.queue_peak; // queue_peak
      v[7] = i.pauses; // pauses
      v[8] = i.ring_wraps; // ring_wraps
      v[9] = i.transfers; // transfers
      v[10] = i.bytes; // bytes
      v[11] = i.last_completion_code; // last_completion
      v[12] = code_xhci_bulk_in_arm_result_t(i.last_arm_result); // last_arm_result
      return OBS_PRESENT;
    }
    case IPC_USB_AUTO_PORTS: {
      usb_auto_enum_select_info_t i = {0};uint64_t time = 0;
      uint16_t pending;uint8_t next;usb_auto_observation(&pending, &next);
      bool valid = usb_cached_selection_get(&i, &time);
      v[0] = pending; // pending
      v[1] = next; // next_port
      v[2] = valid; // cached_valid
      v[3] = valid?time:0; // observed_us
      v[4] = valid?i.pending_ports:0; // observed_pending
      v[5] = valid?i.next_port:0; // observed_next
      v[6] = valid?i.eligible_ports:0; // eligible
      v[7] = valid?i.record_ready_ports:0; // record_ready
      v[8] = valid?i.selected_port:0; // selected
      v[9] = valid?i.free_contexts:0; // free_contexts
      v[10] = valid?i.waiter_headroom:0; // waiter_headroom
      v[11] = valid?i.resources_ready:0; // resources_ready
      v[12] = valid?i.would_admit:0; // would_admit
      return OBS_PRESENT;
    }
    case IPC_USB_AUTO_PORT: {
      usb_cached_port_info_t i;
      if (!usb_cached_port_get((uint8_t)(index+1), &i)) return OBS_UNAVAILABLE;
      v[0] = index; // index
      v[1] = index+1; // port
      v[2] = i.pending; // pending
      v[3] = i.epoch; // epoch
      v[4] = i.valid; // cached_valid
      v[5] = i.valid?i.observed_epoch:0; // observed_epoch
      v[6] = i.valid?i.observed_us:0; // observed_us
      v[7] = i.valid?code_usb_enum_port_result_t(i.admission.result):0; // result
      v[8] = i.valid?i.admission.status:0; // status
      v[9] = i.valid?i.admission.change:0; // change
      v[10] = i.valid?i.admission.generation:0; // generation
      v[11] = i.valid?i.admission.slot_id:0; // slot
      return OBS_PRESENT;
    }
    case IPC_USB_RECOVERY: {
      usb_recovery_info_t i;
      if (!usb_enumeration_recovery_inspect_generation(device->generation, &i))
        return OBS_UNAVAILABLE;
      v[0] = device->generation; // generation
      v[1] = code_usb_recovery_result_t(i.result); // result
      v[2] = i.slot_id; // slot
      v[3] = i.ep0_submitted; // ep0_submitted
      v[4] = i.ep0_completion_seen; // ep0_complete
      v[5] = i.ep0_completion_code; // ep0_code
      v[6] = i.ep0_state_valid; // ep0_state_valid
      v[7] = i.ep0_state_valid?i.ep0_state:0; // ep0_state
      v[8] = i.ep0_late_completions; // ep0_late
      return OBS_PRESENT;
    }
    case IPC_USB_LIFECYCLE: {
      usb_lifecycle_info_t i;usb_lifecycle_run_info_t r = {0};
      if (!usb_lifecycle_inspect_generation(device->generation, &i)) return OBS_UNAVAILABLE;
      bool valid = usb_lifecycle_get_run_info_generation(device->generation, &r);
      v[0] = device->generation; // generation
      v[1] = code_usb_lifecycle_action_t(i.next); // next
      v[2] = i.slot_id; // slot
      v[3] = i.waiters; // waiters
      v[4] = i.quiesced; // quiesced
      v[5] = i.slot_disabled; // disabled
      v[6] = i.cleaned; // cleaned
      v[7] = i.in_started; // in_started
      v[8] = i.in_pending; // in_pending
      v[9] = i.in_completed; // in_completed
      v[10] = valid; // executor_valid
      v[11] = valid?code_usb_lifecycle_run_state_t(r.state):0; // executor_state
      v[12] = valid?code_usb_lifecycle_action_t(r.last_action):0; // last_action
      v[13] = valid?r.steps:0; // steps
      v[14] = valid?r.last_result:0; // last_result
      v[15] = valid?r.last_succeeded:0; // succeeded
      v[16] = valid?code_usb_lifecycle_fault_t(r.fault):0; // fault
      v[17] = valid?r.slot_id:0; // executor_slot
      v[18] = valid?r.command_result:0; // command_result
      v[19] = valid?r.completion_code:0; // completion
      v[20] = valid?r.observed_generation:0; // observed_generation
      return OBS_PRESENT;
    }
  }
  return OBS_UNAVAILABLE;
}
ipc_result_t ipc_usb_observation(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply, size_t capacity) {
  if (!ipc_application_eligible(sender)) return (ipc_result_t){SYSCALL_EACCES, 0};
  size_t expected, size;bool restricted;unsigned int kind;const uint64_t *limits;
  if (!shape(operation, &expected, &size, &restricted, &kind, &limits))
    return (ipc_result_t){SYSCALL_ENOSYS, 0};
  if (restricted && !memory_observation_authority_authorized(sender))
    return (ipc_result_t){SYSCALL_EACCES, 0};
  if (length != expected || (expected && !request) ||
      (expected && kind != 4 && kind != 5 && obs_get32(request+4)) ||
      (kind == 5 && obs_get64(request+8)))return (ipc_result_t){SYSCALL_EINVAL, 0};
  if (capacity<size)return (ipc_result_t){SYSCALL_ENOBUFS, 0};
  uint32_t index = expected?obs_get32(request):0;
  uint64_t identity = kind == 4?obs_get64(request):kind == 2?obs_get64(request+8):0;
  if ((kind == 2 && !identity) || (kind == 3 && !index) || (kind == 4 && !identity) ||
      (kind == 5 && (!index || obs_get32(request+4) >= MIDI_INPUT_MAX_CABLES)))
    return (ipc_result_t){SYSCALL_EINVAL, 0};
  usb_device_t device = {0};uint32_t result = OBS_PRESENT;
  if ((operation == IPC_USB_PROTOCOL && index>64) ||
      ((operation == IPC_USB_ROOT_PORT || operation == IPC_USB_ROOT_PORT_RAW) && index>255) ||
      ((operation == IPC_USB_DEVICE) && index>USB_MANAGED_DEVICE_CAPACITY) ||
      (kind == 2 && index >= USB_MANAGED_DEVICE_CAPACITY) ||
      ((operation == IPC_USB_HUB_CACHED || operation == IPC_USB_AUTO_PORT) && index >= 4))
    return (ipc_result_t){SYSCALL_EINVAL, 0};
  if (operation == IPC_USB_ROOT_PORT || operation == IPC_USB_ROOT_PORT_RAW) {
    uint8_t count;
    if (xhci_port_count(&count) && index>count)
      return (ipc_result_t){SYSCALL_EINVAL, 0};
  }
  if (kind == 2) {
    uint64_t current;
    if (!usb_managed_record_identity(index, &current) || current != identity ||
        !usb_get_device_at(index, &device)) result = OBS_STALE;
  }
  if (kind == 3 || kind == 5) {
    if (!usb_get_device_by_generation(index, &device))result = OBS_STALE;
    index = kind == 5?obs_get32(request+4):index;
  }
  uint64_t values[OBS_MAX_FIELDS] = {0};
  if (result == OBS_PRESENT)result = observe(operation, index, identity, &device, values);
  if (result == OBS_PRESENT)
    for (size_t i = 0;i<(size-8)/8;i++)if (values[i]>limits[i])result = OBS_UNAVAILABLE;
  obs_publish(reply, size, result, values);
  return (ipc_result_t){SYSCALL_OK, size};
}

ipc_result_t ipc_usb_service(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply, size_t capacity) {
  if (operation >= IPC_USB_REQUEST_TARGET && operation <= IPC_USB_REQUEST_TIMING)
    return ipc_usb_requests(sender, operation, request, length, reply, capacity);
  if (operation <= IPC_USB_SET_AUTO_ENABLED)
    return ipc_usb(sender, operation, request, length, reply, capacity);
  return ipc_usb_observation(sender, operation, request, length, reply, capacity);
}
