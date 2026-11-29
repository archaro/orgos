#include "console.h"
#include "console_args.h"
#include "console_usb_internal.h"
#include "xhci.h"
#include "xhci_transfer.h"
#include "usb.h"
#include "usb_hub.h"
#include "usb_enumerate.h"
#include "usb_midi_quirks.h"

static const char *usb_device_state_name(usb_device_state_t state) {
  switch (state) {
    case USB_DEVICE_DETACHED:
      return "Detached";
    case USB_DEVICE_DETECTED:
      return "Detected";
    case USB_DEVICE_ENUMERATING:
      return "Enumerating";
    case USB_DEVICE_CONFIGURED:
      return "Configured";
    case USB_DEVICE_ACTIVE:
      return "Active";
    case USB_DEVICE_DISCONNECTING:
      return "Disconnecting";
    case USB_DEVICE_FAILED:
      return "Failed";
    default:
      return "Unknown";
  }
}

static const char *usb_enum_stage_name(usb_enum_stage_t stage) {
  switch (stage) {
    case USB_ENUM_STAGE_NONE:
      return "None";
    case USB_ENUM_STAGE_DISCOVER:
      return "Port discovery";
    case USB_ENUM_STAGE_ENABLE_SLOT:
      return "Enable Slot";
    case USB_ENUM_STAGE_PREPARE:
      return "Prepare contexts";
    case USB_ENUM_STAGE_ADDRESS:
      return "Address Device";
    case USB_ENUM_STAGE_DEVICE_DESCRIPTOR:
      return "Device descriptor";
    case USB_ENUM_STAGE_CONFIGURATION_DESCRIPTOR:
      return "Configuration descriptor";
    case USB_ENUM_STAGE_SELECT_CONFIGURATION:
      return "Select configuration";
    case USB_ENUM_STAGE_CONFIGURE_BULK:
      return "Configure Bulk endpoints";
    case USB_ENUM_STAGE_MIDI_QUIRK:
      return "MIDI startup quirk";
    case USB_ENUM_STAGE_COMPLETE:
      return "Complete";
    default:
      return "Unknown";
  }
}

void cmd_usb_devices(void) {
  unsigned int records = 0U;
  unsigned int active = 0U;
  unsigned int failed = 0U;
  unsigned int detached = 0U;
  console_puts("USB managed device inventory:\n");
  for (unsigned int i = 0U; i < USB_MANAGED_DEVICE_CAPACITY; i++) {
    usb_device_t device = {0};
    if (!usb_get_device_at(i, &device))
      continue;
    records++;
    switch (device.state) {
      case USB_DEVICE_ACTIVE:
        active++;
        break;
      case USB_DEVICE_FAILED:
        failed++;
        break;
      case USB_DEVICE_DETACHED:
        detached++;
        break;
      default:
        break;
    }
    console_printf("\n  Record %u:\n", i);
    console_printf("    State          : %s\n",
        usb_device_state_name(device.state));
    if (device.generation != 0U)
      console_printf("    Generation     : %u\n",
          (unsigned int)device.generation);
    else
      console_puts("    Generation     : Not assigned\n");
    console_printf("    Root port      : %u\n",
        (unsigned int)device.root_port);
    console_printf("    Parent slot    : %u\n",
        (unsigned int)device.parent_slot);
    console_printf("    Parent port    : %u\n",
        (unsigned int)device.parent_port);
    console_printf("    Speed          : %s\n",
        console_usb_speed_name((uint8_t)device.speed));
    if (device.slot_id != 0U) {
      console_printf("    Slot ID        : %u\n",
          (unsigned int)device.slot_id);
      console_printf("    xHCI quiesced  : %s\n",
          xhci_downstream_is_quiesced(device.slot_id) ? "Yes" : "No");
    } else {
      console_puts("    Slot ID        : Not assigned\n");
      console_puts("    xHCI quiesced  : N/A\n");
    }
    if (device.address != 0U)
      console_printf("    USB address    : %u\n",
          (unsigned int)device.address);
    else
      console_puts("    USB address    : Not assigned\n");
    console_printf("    Vendor ID      : 0x%04x\n",
        (unsigned int)device.vendor_id);
    console_printf("    Product ID     : 0x%04x\n",
        (unsigned int)device.product_id);
    usb_enum_info_t enumeration = {0};
    if (usb_get_enumeration_at(i, &enumeration)) {
      console_printf("    Enumeration    : %s (result %u)\n",
          enumeration.result == USB_ENUM_OK ? "PASS" : "FAILED",
          (unsigned int)enumeration.result);
      console_printf("    Enum stage     : %s\n",
          usb_enum_stage_name(enumeration.stage));
      if (enumeration.result != USB_ENUM_OK)
        console_printf("    Enum detail    : 0x%08x\n",
            (unsigned int)enumeration.detail);
    } else {
      console_puts("    Enumeration    : No recorded attempt\n");
    }
  }
  if (records == 0U)
    console_puts("  No managed device records.\n");
  console_printf("\n  Records  : %u / %u\n",
      records, USB_MANAGED_DEVICE_CAPACITY);
  console_printf("  Active   : %u\n", active);
  console_printf("  Failed   : %u\n", failed);
  console_printf("  Detached : %u\n", detached);
}

void cmd_usb_enumerate(const char *args) {
  unsigned int requested = 0U;
  if (!console_arg_word(&args, "port") || !console_arg_uint(&args, &requested) ||
      !console_arg_end(args) || requested == 0U || requested > 4U) {
    console_puts("Usage: usb enumerate port <1-4>\n");
    return;
  }
  uint8_t port = (uint8_t)requested;
  usb_enum_info_t info = {0};
  usb_enum_result_t outcome = usb_enumerate_port(port, &info);
  bool recorded = outcome == USB_ENUM_ALREADY_ATTEMPTED;
  usb_enum_result_t result = recorded ? info.result : outcome;
  console_puts("USB enumeration:\n");
  console_printf("  Requested port  : %u\n", (unsigned int)port);
  console_printf("  Source          : %s\n",
      recorded ? "Recorded result (no new attempt)" : "Manual request");
  console_printf("  Result          : %u\n", (unsigned int)result);
  console_printf("  Detail          : %u\n", (unsigned int)info.detail);
  if (result == USB_ENUM_NOT_READY) {
    console_puts("USB enumeration: NOT READY\n");
    return;
  }
  if (result != USB_ENUM_OK) {
    console_puts("USB enumeration: FAILED\n");
    return;
  }
  console_printf("  Hub ports       : %u\n", (unsigned int)info.hub_ports);
  console_printf("  Connected port  : %u\n", (unsigned int)info.hub_port);
  console_printf("  Device slot     : %u\n", (unsigned int)info.slot_id);
  usb_device_t device = {0};
  if (usb_get_device_by_slot(info.slot_id, &device))
    console_printf("  Generation      : %u\n",
        (unsigned int)device.generation);
  console_printf("  USB address     : %u\n", (unsigned int)info.address);
  console_printf("  Vendor ID       : 0x%04x\n",
      (unsigned int)info.vendor_id);
  console_printf("  Product ID      : 0x%04x\n",
      (unsigned int)info.product_id);
  if (info.quirks & USB_MIDI_QUIRK_STARTUP_EOX)
    console_puts("  MIDI quirk      : startup EOX\n");
  else
    console_puts("  MIDI quirk      : none\n");
  console_printf("  Config length   : %u\n",
      (unsigned int)info.configuration_length);
  console_printf("  MIDI interface  : %u\n",
      (unsigned int)info.midi.midi_interface);
  console_printf("  Bulk OUT        : 0x%02x, MPS %u\n",
      (unsigned int)info.midi.bulk_out, (unsigned int)info.midi.bulk_out_mps);
  console_printf("  Bulk IN         : 0x%02x, MPS %u\n",
      (unsigned int)info.midi.bulk_in, (unsigned int)info.midi.bulk_in_mps);
  console_puts("USB enumeration: PASS\n");
}

static const char *xhci_ep_state_name(uint8_t state) {
  switch (state) {
    case 0U: return "Disabled";
    case 1U: return "Running";
    case 2U: return "Halted";
    case 3U: return "Stopped";
    case 4U: return "Error";
    default: return "Unknown";
  }
}

void cmd_usb_enumstate(const char *args) {
  unsigned int index = 0U;
  if (!console_arg_word(&args, "record") || !console_arg_uint(&args, &index) ||
      !console_arg_end(args) || index >= USB_MANAGED_DEVICE_CAPACITY) {
    console_puts("Usage: usb enumstate record <0-3>\n");
    return;
  }
  usb_enum_info_t info = {0};
  if (!usb_get_enumeration_at(index, &info)) {
    console_printf("No enumeration attempt recorded for record %u.\n", index);
    return;
  }
  usb_device_t device = {0};
  bool have_device = usb_get_device_at(index, &device);
  console_printf("USB enumeration state (record %u):\n", index);
  if (have_device && device.generation != 0U) {
    console_printf("  Generation   : %u\n", (unsigned int)device.generation);
  } else {
    console_puts("  Generation   : Not assigned\n");
  }
  console_printf("  Result       : %u\n", (unsigned int)info.result);
  console_printf("  Detail       : 0x%08x\n", (unsigned int)info.detail);
  console_printf("  Stage        : %s\n", usb_enum_stage_name(info.stage));
  console_printf("  Hub port     : %u\n", (unsigned int)info.hub_port);
  console_printf("  Slot attempt : %s\n", info.slot_attempted ? "Yes" : "No");
  console_printf("  Slot known   : %s\n", info.slot_confirmed ? "Yes" : "No");
  console_printf("  Slot ID      : %u\n", (unsigned int)info.slot_id);
  console_printf("  Prepare tried: %s\n",
      info.prepare_attempted ? "Yes" : "No");
  console_printf("  Address tried: %s\n",
      info.address_attempted ? "Yes" : "No");
  console_printf("  Bulk tried   : %s\n", info.bulk_attempted ? "Yes" : "No");
  console_printf("  EP0 failed   : %s\n",
      info.ep0_operation_failed ? "Yes" : "No");
  console_printf("  EP0 result   : %u\n", (unsigned int)info.ep0_result);
  // Inspect hardware endpoint state only when
  // the slot still belongs to this exact record.
  usb_device_t owner = {0};
  xhci_downstream_transfer_state_t transfers = {0};
  if (info.slot_id == 0U || !have_device || device.slot_id != info.slot_id ||
      !usb_get_device_by_slot(info.slot_id, &owner) ||
      owner.generation != device.generation ||
      owner.root_port != device.root_port ||
      owner.parent_slot != device.parent_slot ||
      owner.parent_port != device.parent_port ||
      !xhci_downstream_transfer_state(info.slot_id, &transfers) ||
      transfers.slot_id != info.slot_id)
    return;
  if (transfers.ep0_state_valid) {
    console_printf("  EP0 endpoint : %s (%u)\n",
        xhci_ep_state_name(transfers.ep0_state),
        (unsigned int)transfers.ep0_state);
  } else {
    console_puts("  EP0 endpoint : Unavailable\n");
  }
  console_printf("  EP0 submitted: %s\n",
      transfers.ep0_submitted ? "Yes" : "No");
  console_printf("  EP0 complete : %s\n",
      transfers.ep0_completion_seen ? "Yes" : "No");
  console_printf("  EP0 code     : %u\n",
      (unsigned int)transfers.ep0_completion_code);
  console_printf("  EP0 latched  : %s\n",
      transfers.ep0_failed ? "Yes" : "No");
}

static const char *usb_recovery_result_name(
    usb_recovery_result_t result) {
  switch (result) {
    case USB_RECOVERY_READY:
      return "Ready";
    case USB_RECOVERY_READY_EP0_ERROR:
      return "Ready (confirmed EP0 error)";
    case USB_RECOVERY_READY_EP0_LATE_SUCCESS:
      return "Ready (reconciled late EP0 success)";
    case USB_RECOVERY_NO_FAILED_DEVICE:
      return "No failed device";
    case USB_RECOVERY_NO_CONFIRMED_SLOT:
      return "Slot not confirmed";
    case USB_RECOVERY_ADDRESS_UNCONFIRMED:
      return "Address not confirmed";
    case USB_RECOVERY_BULK_ATTEMPTED:
      return "Bulk configuration attempted";
    case USB_RECOVERY_ALREADY_QUIESCED:
      return "Teardown already started";
    case USB_RECOVERY_EP0_ERROR_COMPLETION:
      return "EP0 error completion";
    case USB_RECOVERY_EP0_OUTCOME_UNKNOWN:
      return "EP0 outcome uncertain";
    case USB_RECOVERY_EP0_FAULT:
      return "EP0 operation fault";
    case USB_RECOVERY_TRANSFER_BUSY:
      return "Transfers still active";
    case USB_RECOVERY_TRANSFER_STATE_UNAVAILABLE:
      return "Transfer state unavailable";
    default:
      return "Unknown";
  }
}

void cmd_usb_recover_status(const char *args) {
  uint32_t generation = 0U;
  if (!console_arg_generation(args, &generation)) {
    console_puts("Usage: usb recover status <generation>\n");
    return;
  }
  usb_recovery_info_t info = {0};
  if (!usb_enumeration_recovery_inspect_generation(generation, &info)) {
    console_puts("USB recovery generation unavailable.\n");
    return;
  }
  console_printf("USB enumeration recovery (generation %u):\n",
      (unsigned int)generation);
  console_printf("  Decision   : %s\n",
      usb_recovery_result_name(info.result));
  console_printf("  Slot       : %u\n", (unsigned int)info.slot_id);
  console_printf("  Submitted  : %s\n", info.ep0_submitted ? "Yes" : "No");
  console_printf("  Completed  : %s\n",
      info.ep0_completion_seen ? "Yes" : "No");
  console_printf("  Code       : %u\n",
      (unsigned int)info.ep0_completion_code);
  console_printf("  Late events: %u\n",
      (unsigned int)info.ep0_late_completions);
  if (info.ep0_state_valid) {
    console_printf("  EP0 state  : %s (%u)\n",
        xhci_ep_state_name(info.ep0_state), (unsigned int)info.ep0_state);
  } else {
    console_puts("  EP0 state  : Unavailable\n");
  }
}

void cmd_usb_recover(const char *args) {
  uint32_t generation = 0U;
  if (!console_arg_generation(args, &generation)) {
    console_puts("Usage: usb recover <generation>\n");
    return;
  }
  if (!usb_service_available()) {
    console_puts("USB recovery: SERVICE UNAVAILABLE\n");
    return;
  }
  usb_recovery_info_t recovery = {0};
  if (!usb_enumeration_recovery_inspect_generation(generation, &recovery) ||
      (recovery.result != USB_RECOVERY_READY &&
       recovery.result != USB_RECOVERY_READY_EP0_ERROR &&
       recovery.result != USB_RECOVERY_READY_EP0_LATE_SUCCESS)) {
    console_puts("USB recovery: NOT READY\n");
    return;
  }
  if (!usb_enumeration_recovery_begin_generation(generation)) {
    console_puts("USB recovery: FAILED\n");
    return;
  }
  if (!usb_lifecycle_arm_generation(generation)) {
    console_puts("USB recovery: QUIESCED, NOT ARMED\n");
    return;
  }
  console_printf("USB recovery: STARTED (generation %u)\n",
      (unsigned int)generation);
}

void cmd_usb_transfers(const char *args) {
  uint32_t generation = 0U;
  if (!console_arg_generation(args, &generation)) {
    console_puts("Usage: usb transfers <generation>\n");
    return;
  }
  usb_device_t device = {0};
  usb_device_t slot_owner = {0};
  xhci_downstream_transfer_state_t state = {0};
  if (!usb_get_device_by_generation(generation, &device) ||
      device.slot_id == 0U ||
      !usb_get_device_by_slot(device.slot_id, &slot_owner) ||
      slot_owner.generation != generation ||
      slot_owner.root_port != device.root_port ||
      slot_owner.parent_slot != device.parent_slot ||
      slot_owner.parent_port != device.parent_port ||
      !xhci_downstream_transfer_state(device.slot_id, &state) ||
      state.slot_id != device.slot_id) {
    console_puts("Transfer state unavailable.\n");
    return;
  }
  console_printf("Downstream xHCI transfers (generation %u):\n",
      (unsigned int)generation);
  console_printf("  Slot          : %u\n", (unsigned int)state.slot_id);
  console_printf("  Quiesced      : %s\n", state.quiesced ? "Yes" : "No");
  console_printf("  Active waiters: %u\n",
      (unsigned int)state.active_waiters);
  console_printf("  EP0 active    : %s\n", state.ep0_active ? "Yes" : "No");
  console_printf("  EP0 fault     : %s\n", state.ep0_failed ? "Yes" : "No");
  console_printf("  EP0 submitted : %s\n",
      state.ep0_submitted ? "Yes" : "No");
  console_printf("  EP0 complete  : %s\n",
      state.ep0_completion_seen ? "Yes" : "No");
  console_printf("  EP0 code      : %u\n",
      (unsigned int)state.ep0_completion_code);
  console_printf("  EP0 uncertain : %s\n",
      state.ep0_uncertain ? "Yes" : "No");
  console_printf("  EP0 late events: %u\n",
      (unsigned int)state.ep0_late_completions);
  if (state.ep0_state_valid) {
    console_printf("  EP0 endpoint  : %s (%u)\n",
        xhci_ep_state_name(state.ep0_state), (unsigned int)state.ep0_state);
  } else {
    console_puts("  EP0 endpoint  : Unavailable\n");
  }
  console_printf("  Bulk OUT      : %s\n",
      state.bulk_out_active ? "Active" : "Idle");
  console_printf("  Bulk IN stream: %s\n",
      state.bulk_in_started ? "Started" : "Not started");
  console_printf("  Bulk IN TD    : %s\n",
      state.bulk_in_pending ? "Pending" : "Not pending");
  console_printf("  IN completed  : %s\n",
      state.bulk_in_completed ? "Yes" : "No");
  console_printf("  Bulk IN failed: %s\n",
      state.bulk_in_failed ? "Yes" : "No");
  console_printf("  IN completion : %u\n",
	  (unsigned int)state.bulk_in_completion_code);
  if (state.endpoint_states_valid) {
    console_printf("  IN endpoint   : %s (%u)\n",
        xhci_ep_state_name(state.bulk_in_ep_state),
        (unsigned int)state.bulk_in_ep_state);
    console_printf("  OUT endpoint  : %s (%u)\n",
        xhci_ep_state_name(state.bulk_out_ep_state),
        (unsigned int)state.bulk_out_ep_state);
  } else {
    console_puts("  Endpoint state: Unavailable\n");
  }
}

static const char *usb_lifecycle_action_name(usb_lifecycle_action_t action) {
  switch (action) {
    case USB_LIFECYCLE_IDLE: return "Idle";
    case USB_LIFECYCLE_RECONCILE_IN: return "Reconcile IN";
    case USB_LIFECYCLE_STOP_OUT: return "Stop Bulk OUT";
    case USB_LIFECYCLE_STOP_IN: return "Stop Bulk IN";
    case USB_LIFECYCLE_DISABLE: return "Disable Slot";
    case USB_LIFECYCLE_RETIRE_IN: return "Retire Bulk IN";
    case USB_LIFECYCLE_CLEANUP: return "Release DMA";
    case USB_LIFECYCLE_DETACH: return "Detach device";
    case USB_LIFECYCLE_RECYCLE: return "Recycle xHCI";
    case USB_LIFECYCLE_REARM: return "Rearm enumeration";
    case USB_LIFECYCLE_BLOCKED: return "Blocked";
    default: return "Unknown";
  }
}

static const char *usb_lifecycle_run_name(
    usb_lifecycle_run_state_t state) {
  switch (state) {
    case USB_LIFECYCLE_RUN_DISARMED: return "Disarmed";
    case USB_LIFECYCLE_RUN_ARMED: return "Armed";
    case USB_LIFECYCLE_RUN_COMPLETE: return "Complete";
    case USB_LIFECYCLE_RUN_FAILED: return "Failed";
    default: return "Unknown";
  }
}

static const char *usb_lifecycle_fault_name(usb_lifecycle_fault_t fault) {
  switch (fault) {
    case USB_LIFECYCLE_FAULT_NONE:
      return "None";
    case USB_LIFECYCLE_FAULT_INSPECTION:
      return "Inspection failed";
    case USB_LIFECYCLE_FAULT_GENERATION:
      return "Generation mismatch";
    case USB_LIFECYCLE_FAULT_BLOCKED:
      return "Blocked action";
    case USB_LIFECYCLE_FAULT_OPERATION:
      return "Operation failed";
    case USB_LIFECYCLE_FAULT_XHCI_SERVICE:
      return "xHCI service failure";
    case USB_LIFECYCLE_FAULT_ROOT_PORT:
      return "Root port failure";
    case USB_LIFECYCLE_FAULT_HUB:
      return "Hub service failure";
    default:
      return "Unknown";
  }
}

void cmd_usb_lifecycle_status(const char *args) {
  uint32_t generation = 0U;
  if (!console_arg_generation(args, &generation)) {
    console_puts("Usage: usb lifecycle status <generation>\n");
    return;
  }
  usb_lifecycle_info_t state = {0};
  if (!usb_lifecycle_inspect_generation(generation, &state)) {
    console_puts("USB lifecycle generation unavailable.\n");
    return;
  }
  console_printf("USB lifecycle (generation %u):\n",
      (unsigned int)generation);
  console_printf("  Slot         : %u\n", (unsigned int)state.slot_id);
  console_printf("  Quiesced     : %s\n", state.quiesced ? "Yes" : "No");
  console_printf("  Disabled     : %s\n", state.slot_disabled ? "Yes" : "No");
  console_printf("  Cleaned      : %s\n", state.cleaned ? "Yes" : "No");
  console_printf("  Waiters      : %u\n", (unsigned int)state.waiters);
  console_printf("  IN started   : %s\n", state.in_started ? "Yes" : "No");
  console_printf("  IN pending   : %s\n", state.in_pending ? "Yes" : "No");
  console_printf("  IN completed : %s\n", state.in_completed ? "Yes" : "No");
  console_printf("  Next action  : %s\n",
      usb_lifecycle_action_name(state.next));
  usb_lifecycle_run_info_t run = {0};
  if (!usb_lifecycle_get_run_info_generation(generation, &run)) {
    console_puts("\n  Executor     : None recorded\n");
    return;
  }
  console_puts("\nLifecycle executor:\n");
  console_printf("  State       : %s\n", usb_lifecycle_run_name(run.state));
  console_printf("  Generation  : %u\n", (unsigned int)run.generation);
  console_printf("  Steps       : %u\n", (unsigned int)run.steps);
  console_printf("  Last action : %s\n",
      usb_lifecycle_action_name(run.last_action));
  console_printf("  Last result : %u\n", (unsigned int)run.last_result);
  console_printf("  Succeeded   : %s\n", run.last_succeeded ? "Yes" : "No");
  console_printf("  Fault       : %s\n", usb_lifecycle_fault_name(run.fault));
  console_printf("  Slot        : %u\n", (unsigned int)run.slot_id);
  console_printf("  Observed gen: %u\n",
      (unsigned int)run.observed_generation);
  console_printf("  Command     : %u\n", (unsigned int)run.command_result);
  console_printf("  Completion  : %u\n", (unsigned int)run.completion_code);
}

void cmd_usb_lifecycle_port(const char *args) {
  uint32_t generation = 0U;
  if (!console_arg_generation(args, &generation)) {
    console_puts("Usage: usb lifecycle port <generation>\n");
    return;
  }
  usb_lifecycle_port_info_t info = {0};
  if (!usb_lifecycle_port_inspect_generation(generation, &info)) {
    console_puts("USB lifecycle port unavailable.\n");
    return;
  }
  console_puts("USB lifecycle physical port:\n");
  console_printf("  Generation  : %u\n", (unsigned int)info.generation);
  console_printf("  Hub port    : %u\n", (unsigned int)info.port);
  console_printf("  Connected   : %s\n", info.connected ? "Yes" : "No");
  console_printf("  Powered     : %s\n", info.powered ? "Yes" : "No");
  console_printf("  Status      : 0x%04x\n",
      (unsigned int)info.current_status);
  console_printf("  Change      : 0x%04x\n",
      (unsigned int)info.current_change);
  console_printf("  Last notify : %s\n",
      info.notification_seen ? "Yes" : "No");
  console_printf("  Sequence    : %u\n", (unsigned int)info.last_sequence);
  console_printf("  Last status : 0x%04x\n", (unsigned int)info.last_status);
  console_printf("  Last change : 0x%04x\n", (unsigned int)info.last_change);
  usb_init_info_t root = {0};
  xhci_connection_ownership_t ownership = XHCI_CONNECTION_UNCERTAIN;
  if (usb_get_init_info(&root) && root.result == USB_INIT_OK) {
    (void)xhci_downstream_connection_ownership(
        root.root_port, root.slot_id, info.port, &ownership);
  }
  const char *owner_name = "Uncertain";
  switch (ownership) {
    case XHCI_CONNECTION_UNOWNED:
      owner_name = "Unowned";
      break;
    case XHCI_CONNECTION_OWNED:
      owner_name = "Owned";
      break;
    default:
      break;
  }
  console_printf("  xHCI owner  : %s\n", owner_name);
}

