#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "console.h"
#include "application.identity.h"
#include "console_args.h"
#include "console_usb_internal.h"
#include "pcie.h"
#include "xhci.h"
#include "xhci_transfer.h"
#include "usb.h"
#include "usb_hub.h"

void cmd_usb_test_ep0match(void) {
  bool passed = xhci_ep0_match_selftest();
  console_printf("EP0 TD matching: %s\n", passed ? "PASS" : "FAILED");
}

void cmd_usb_test_noops(void) {
  const unsigned int count = 600U;
  console_puts("Executing 600 sequential No Op commands...\n");
  for (unsigned int i = 0; i < count; i++) {
    xhci_noop_info_t info;
    xhci_noop_result_t status = xhci_noop(&info);
    if (status != XHCI_NOOP_OK) {
      console_puts("FAILED at command ");
      console_putu32(i + 1U);
      console_puts(" (result ");
      console_putu32((uint32_t)status);
      console_puts(").\n");
      usb_service();
      return;
    }
    if ((i + 1U) % 100U == 0) {
      console_puts("  Completed ");
      console_putu32(i + 1U);
      console_putc('\n');
    }
  }
  console_puts("All 600 commands completed successfully.\n");
}

const char *console_usb_speed_name(uint8_t speed) {
  switch (speed) {
    case 1: return "Full (12 Mb/s)";
    case 2: return "Low (1.5 Mb/s)";
    case 3: return "High (480 Mb/s)";
    case 4: return "Super (5 Gb/s)";
    case 5: return "SuperSpeedPlus";
    default: return "Unknown or not negotiated";
  }
}

#if !EMBEDDED_APPLICATION_IS_CONSOLE
void cmd_usb_hubports(void) {
  usb_hub_init_info_t hub = {0};
  if (!usb_hub_get_init_info(&hub) ||
      hub.result != USB_HUB_INIT_OK || hub.ports == 0U) {
    console_puts("Internal USB hub not initialised.\n");
    return;
  }
  console_printf("Internal USB hub downstream ports (%u):\n",
      (unsigned int)hub.ports);
  for (uint8_t port = 1U; port <= hub.ports; port++) {
    usb_hub_port_t info;
    usb_hub_result_t result = usb_hub_port_status(port, &info);
    console_puts("  Port ");
    console_putu32(port);
    console_puts(":\n");
    if (result != USB_HUB_OK) {
      console_puts("    FAILED (hub result ");
      console_putu32((uint32_t)result);
      console_puts(", transfer ");
      console_putu32((uint32_t)info.transfer_result);
      console_puts(", completion ");
      console_putu32(info.completion_code);
      console_puts(")\n");
      continue;
    }
    uint16_t status = info.status;
    uint16_t change = info.change;
    console_puts("    Status     : 0x");
    console_puthex(status, 4);
    console_putc('\n');
    console_puts("    Change     : 0x");
    console_puthex(change, 4);
    console_putc('\n');
    console_puts("    Connected  : ");
    console_puts((status & (1U << 0)) ? "Yes\n" : "No\n");
    console_puts("    Enabled    : ");
    console_puts((status & (1U << 1)) ? "Yes\n" : "No\n");
    console_puts("    Suspended  : ");
    console_puts((status & (1U << 2)) ? "Yes\n" : "No\n");
    console_puts("    Overcurrent: ");
    console_puts((status & (1U << 3)) ? "Yes\n" : "No\n");
    console_puts("    Resetting  : ");
    console_puts((status & (1U << 4)) ? "Yes\n" : "No\n");
    console_puts("    Powered    : ");
    console_puts((status & (1U << 8)) ? "Yes\n" : "No\n");
    console_puts("    Speed      : ");
    if (!(status & (1U << 0)))
      console_puts("No device\n");
    else if (!(status & (1U << 1)))
      console_puts("Not yet established\n");
    else if (status & (1U << 10))
      console_puts("High Speed (480 Mb/s)\n");
    else if (status & (1U << 9))
      console_puts("Low Speed (1.5 Mb/s)\n");
    else
      console_puts("Full Speed (12 Mb/s)\n");
    console_puts("    Changes    :");
    if (change == 0U) {
      console_puts(" None");
    } else {
      if (change & (1U << 0))
        console_puts(" Connection");
      if (change & (1U << 1))
        console_puts(" Enable");
      if (change & (1U << 2))
        console_puts(" Suspend");
      if (change & (1U << 3))
        console_puts(" Overcurrent");
      if (change & (1U << 4))
        console_puts(" Reset");
    }
    console_putc('\n');
  }
}

void cmd_usb_auto_ports(void) {
  usb_auto_enum_select_info_t info = {0};
  if (!usb_auto_enum_select_inspect(&info)) {
    console_puts("USB candidate selection unavailable.\n");
    return;
  }
  console_puts("USB per-port enumeration scheduler:\n");
  console_printf("  Pending mask  : 0x%04x\n",
      (unsigned int)info.pending_ports);
  console_printf("  Eligible mask : 0x%04x\n",
      (unsigned int)info.eligible_ports);
  console_printf("  Record mask   : 0x%04x\n",
      (unsigned int)info.record_ready_ports);
  console_printf("  Next port     : %u\n", (unsigned int)info.next_port);
  console_printf("  Free contexts : %u\n", info.free_contexts);
  console_printf("  Waiter room   : %u\n", info.waiter_headroom);
  console_printf("  Resources     : %s\n",
      info.resources_ready ? "Ready" : "Blocked");
  if (info.selected_port != 0U)
    console_printf("  Candidate     : Port %u\n",
        (unsigned int)info.selected_port);
  else
    console_puts("  Candidate     : None\n");
  console_printf("  Would admit   : %s\n", info.would_admit ? "Yes" : "No");
  for (unsigned int port = 1U; port <= 4U; port++) {
    uint16_t bit = (uint16_t)(1U << port);
    uint32_t epoch = usb_auto_enum_port_request_epoch((uint8_t)port);
    const char *state = "None";
    if (info.pending_ports & bit)
      state = (info.eligible_ports & bit) ? "Eligible" : "Blocked";
    console_printf("  Port %u        : %s", port, state);
    if (epoch != 0U)
      console_printf(" (request %u)", (unsigned int)epoch);
    console_putc('\n');
  }
  console_puts("  Dispatch      : Independent per-port\n");
}

#endif

void cmd_usb_auto(const char *args) {
#if !EMBEDDED_APPLICATION_IS_CONSOLE
  if (console_arg_command(&args, "on")) {
    usb_auto_enum_set_enabled(true);
    console_puts("USB auto enumeration: ON\n");
    return;
  }
  if (console_arg_command(&args, "off")) {
    usb_auto_enum_set_enabled(false);
    console_puts("USB auto enumeration: OFF\n");
    return;
  }
  if (console_arg_command(&args, "ports")) {
    cmd_usb_auto_ports();
    return;
  }
#endif
#if EMBEDDED_APPLICATION_IS_CONSOLE
  console_puts("Use EL0 usb auto for policy and cached admission observations.\n");
#else
  console_puts("EL1: usb auto ports (live); policy controls are in EL0 or diagnostic firmware\n");
#endif
}

