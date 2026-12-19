#include "console.h"
#include "application.identity.h"

#if !EMBEDDED_APPLICATION_IS_CONSOLE
#include "console_args.h"
#include "console_usb_internal.h"
#include "xhci.h"
#include "xhci_transfer.h"
#include "usb.h"
#include "usb_hub.h"
#include "usb_enumerate.h"
#include "usb_midi_quirks.h"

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


#endif
