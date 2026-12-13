#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "console.h"
#include "console_args.h"
#include "console_usb_internal.h"
#include "pcie.h"
#include "xhci.h"
#include "xhci_transfer.h"
#include "usb.h"
#include "usb_hub.h"

void cmd_usb_capabilities(void) {
  if (!pcie_xhci_ready()) {
    console_puts("VL805 PCI resources are not configured.\n");
    return;
  }

  xhci_info_t info;
  if (!xhci_probe(&info)) {
    console_puts("xHCI capability probe failed.\n");
    return;
  }
  console_puts("\nVL805 xHCI controller:\n");
  console_puts("  Capability length : ");
  console_putu32(info.capability_length);
  console_putc('\n');
  console_puts("  xHCI version      : 0x");
  console_puthex(info.version, 4);
  console_putc('\n');
  console_puts("  Maximum slots     : ");
  console_putu32(info.max_slots);
  console_putc('\n');
  console_puts("  Maximum interrupters: ");
  console_putu32(info.max_interrupters);
  console_putc('\n');
  console_puts("  Maximum ports     : ");
  console_putu32(info.max_ports);
  console_putc('\n');
  console_puts("  Doorbell offset   : 0x");
  console_puthex(info.doorbell_offset, 8);
  console_putc('\n');
  console_puts("  Runtime offset    : 0x");
  console_puthex(info.runtime_offset, 8);
  console_putc('\n');
}

void cmd_usb_state(void) {
  uint16_t pci_command;
  xhci_state_t state;

  if (!pcie_xhci_get_command(&pci_command)) {
    console_puts("Cannot read VL805 PCI command register.\n");
    return;
  }

  if (!xhci_get_state(&state)) {
    console_puts("Cannot read xHCI operational registers.\n");
    return;
 }

  console_puts("VL805 PCI configuration:\n");
  console_puts("  PCI command    : 0x");
  console_puthex(pci_command, 4);
  console_putc('\n');
  console_puts("  Memory decode  : ");
  console_puts((pci_command & (1U << 1)) ?  "Enabled\n" : "Disabled\n");
  console_puts("  Bus mastering  : ");
  console_puts((pci_command & (1U << 2)) ?  "Enabled\n" : "Disabled\n");
  console_puts("\nxHCI operational state:\n");
  console_puts("  USBCMD         : 0x");
  console_puthex(state.command, 8);
  console_putc('\n');
  console_puts("  USBSTS         : 0x");
  console_puthex(state.status, 8);
  console_putc('\n');
  console_puts("  Controller     : ");
  console_puts((state.status & 1U) ?  "Halted\n" : "Running\n");
  console_puts("  Not ready      : ");
  console_puts((state.status & (1U << 11)) ?  "Yes\n" : "No\n");
  console_puts("  Page size bits : 0x");
  console_puthex(state.pagesize, 8);
  console_putc('\n');
  console_puts("  CONFIG         : 0x");
  console_puthex(state.config, 8);
  console_putc('\n');
  console_puts("  CRCR           : 0x");
  console_puthex64(state.command_ring);
  console_putc('\n');
  console_puts("  DCBAAP         : 0x");
  console_puthex64(state.dcbaa);
  console_putc('\n');
  console_puts("\nxHCI DMA capability:\n");
  console_puts("  HCCPARAMS1     : 0x");
  console_puthex(state.hccparams1, 8);
  console_puts("\n  AC64           : ");
  console_puts((state.hccparams1 & 1U) ? "Yes\n" : "No\n");
}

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

static const char *usb_link_name(uint8_t state) {
  switch (state) {
    case 0: return "U0";
    case 1: return "U1";
    case 2: return "U2";
    case 3: return "U3";
    case 4: return "Disabled";
    case 5: return "RxDetect";
    case 6: return "Inactive";
    case 7: return "Polling";
    case 8: return "Recovery";
    case 9: return "Hot Reset";
    case 10: return "Compliance";
    case 11: return "Test";
    case 15: return "Resume";
    default: return "Reserved";
  }
}

void cmd_usb_events(void) {
  xhci_event_stats_t stats;
  if (!xhci_event_get_stats(&stats)) {
    console_puts("Unable to read USB event statistics.\n");
    return;
  }
  console_puts("USB event statistics:\n");
  console_puts("  Port changes     : ");
  console_putu32(stats.port_changes);
  console_putc('\n');
  console_puts("  Last changed port: ");
  console_putu32(stats.last_port);
  console_putc('\n');
  console_puts("  Last event status: 0x");
  console_puthex(stats.last_status, 8);
  console_putc('\n');
  console_puts("  Last event ctrl  : 0x");
  console_puthex(stats.last_control, 8);
  console_putc('\n');
  console_printf("  Routed commands : %u\n",
      (unsigned int)stats.command_events);
  console_printf("  Routed transfers: %u\n",
      (unsigned int)stats.transfer_events);
  console_printf("  Event read errors: %u\n",
      (unsigned int)stats.read_errors);
  console_printf("  Unhandled events: %u\n",
      (unsigned int)stats.unhandled_events);
  console_printf("    Unsupported   : %u\n",
      (unsigned int)stats.unsupported_events);
  console_printf("    Unmatched     : %u\n",
      (unsigned int)stats.unmatched_events);
  console_printf("    Duplicate     : %u\n",
      (unsigned int)stats.duplicate_events);
  if (stats.unhandled_events != 0U) {
    console_puts("  Last unhandled event:\n");
    console_printf("    Parameter: %016llx\n",
        (unsigned long long)stats.last_unhandled_parameter);
    console_printf("    Status   : %08x\n",
        (unsigned int)stats.last_unhandled_status);
    console_printf("    Control  : %08x\n",
        (unsigned int)stats.last_unhandled_control);
  }
  console_printf("  Port queue depth: %u\n",
      (unsigned int)stats.port_queue_depth);
  console_printf("  Port queue peak : %u\n",
      (unsigned int)stats.port_queue_peak);
  console_printf("  Port queue overflows: %u\n",
      (unsigned int)stats.port_queue_overflows);
  console_printf("  Service calls   : %llu\n",
      (unsigned long long)stats.service_calls);
  console_printf("  Service events  : %llu\n",
      (unsigned long long)stats.service_events);
  console_printf("  Sync IN services: %llu\n",
      (unsigned long long)stats.sync_in_services);
  console_printf("  Service failures: %u\n",
      (unsigned int)stats.service_failures);
  usb_port_monitor_info_t ports = {0};
  if (usb_get_port_monitor_info(&ports)) {
    console_printf("  Port events processed: %u\n",
        (unsigned int)ports.processed);
    console_printf("  Port service failures: %u\n",
        (unsigned int)ports.failures);
    console_printf("  Last serviced port   : %u\n",
        (unsigned int)ports.last_port);
    console_printf("  Last completion code : %u\n",
        (unsigned int)ports.last_completion_code);
    console_printf("  Last PORTSC          : %08x\n",
        (unsigned int)ports.last_portsc);
    console_printf("  Internal hub fault   : %s\n",
        ports.root_fault ? "Yes" : "No");
  }
}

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

static void usb_topology_port_detail(const xhci_port_t *port) {
  console_printf("    PORTSC       : 0x%08x\n", (unsigned int)port->portsc);
  console_printf("    Overcurrent  : %s\n", port->overcurrent ? "Yes" : "No");
  console_printf("    Reset active : %s\n", port->resetting ? "Yes" : "No");
  const struct { bool set; const char *name; } flags[] = {
    {port->connect_change, "CSC"},
    {port->enable_change, "PEC"},
    {port->warm_reset_change, "WRC"},
    {port->overcurrent_change, "OCC"},
    {port->reset_change, "PRC"},
    {port->link_change, "PLC"},
    {port->config_error_change, "CEC"}
  };
  bool changed = false;
  console_puts("    Change flags :");
  for (unsigned int i = 0U; i < sizeof(flags) / sizeof(flags[0]); i++) {
    if (!flags[i].set)
      continue;
    console_printf(" %s", flags[i].name);
    changed = true;
  }
  if (!changed)
    console_puts(" None");
  console_putc('\n');
}

void cmd_usb_topology(bool detail) {
  uint8_t total_ports = 0U;
  if (!xhci_port_count(&total_ports)) {
    console_puts("USB root-port topology unavailable.\n");
    return;
  }
  // Track which root ports are described by
  // Supported Protocol capabilities. This is
  // temporary diagnostic data, not controller state.
  bool covered[256] = {false};
  usb_init_info_t root = {0};
  bool hub_known = usb_get_init_info(&root) && root.result == USB_INIT_OK &&
      root.slot_id != 0U && root.address != 0U;
  console_printf("xHCI root-port topology (%u ports):\n",
      (unsigned int)total_ports);
  unsigned int index = 0U;
  for (;;) {
    xhci_protocol_t protocol = {0};
    bool found = false;
    if (!xhci_protocol_get(index, &protocol, &found)) {
      console_printf( "Supported Protocol inspection failed at index %u.\n",
          index);
      return;
    }
    if (!found)
      break;
    console_printf("\nProtocol %u: ", index);
    // The USB protocol name is "USB ", stored
    // as a little-endian 32-bit register value.
    if (protocol.name == 0x20425355U) {
      // Revision fields use BCD. For example,
      // minor 0x10 denotes USB 3.1.
      console_printf("USB %u.%u", (unsigned int)protocol.major,
          (unsigned int)(protocol.minor >> 4));
      if ((protocol.minor & 0x0fU) != 0U)
        console_printf(".%u", (unsigned int)(protocol.minor & 0x0fU));
    } else {
      console_printf("Unknown protocol (name 0x%08x)", protocol.name);
    }
    console_printf("\n  Capability offset : 0x%04x\n", protocol.offset);
    console_printf("  Port offset       : %u\n",
        (unsigned int)protocol.first_port);
    console_printf("  Port count        : %u\n",
        (unsigned int)protocol.port_count);
    console_printf("  Slot type         : %u\n",
        (unsigned int)protocol.slot_type);
    console_printf("  Speed ID count    : %u\n",
        (unsigned int)protocol.speed_id_count);
    unsigned int first = protocol.first_port;
    unsigned int count = protocol.port_count;
    // Root ports are numbered from 1 to MaxPorts.
    // Never inspect a range outside that boundary.
    if (first == 0U || count == 0U || first + count - 1U > total_ports) {
      console_puts("  INVALID root-port range.\n");
      index++;
      continue;
    }
    for (unsigned int number = first; number < first + count; number++) {
      if (covered[number])
        console_printf( "  WARNING: root port %u appears in multiple "
            "protocol ranges.\n", number);
      covered[number] = true;
      xhci_port_t port = {0};
      if (!xhci_port_read((uint8_t)number, &port)) {
        console_printf("  Root port %u: unavailable.\n", number);
        continue;
      }
      console_printf( "  Root port %u: %s, %s, %s", number,
          port.connected ? "Connected" : "Disconnected",
          port.enabled ? "Enabled" : "Disabled",
          port.powered ? "Powered" : "Unpowered");
      if (port.connected)
        console_printf(", %s", console_usb_speed_name(port.speed));
      console_printf(", link %s", usb_link_name(port.link_state));
      if (hub_known && number == root.root_port)
        console_printf( " [internal hub, slot %u, address %u]",
            (unsigned int)root.slot_id, (unsigned int)root.address);
      console_putc('\n');
      if (detail)
        usb_topology_port_detail(&port);
    }
    index++;
  }
  if (index == 0U)
    console_puts("\nNo Supported Protocol capabilities found.\n");
  // Detect root ports which have no protocol
  // capability describing them. Do not read
  // their PORTSC registers.
  for (unsigned int number = 1U; number <= total_ports; number++) {
    if (!covered[number])
      console_printf( "WARNING: root port %u has no protocol mapping.\n",
          number);
  }
  if (hub_known) {
    usb_hub_init_info_t hub = {0};
    if (usb_hub_get_init_info(&hub) && hub.result == USB_HUB_INIT_OK)
      console_printf( "\nInternal USB hub: %u downstream ports "
          "(inspect with usb hubports).\n", (unsigned int)hub.ports);
  }
  console_puts( "\nNote: protocol ranges do not identify physical "
      "USB socket pairings.\n");
  console_puts( "SuperSpeed root-port enumeration is not yet implemented.\n");
}

void cmd_usb_changes(void) {
  usb_change_stats_t stats = {0};
  if (!usb_change_get_stats(&stats)) {
    console_puts("USB change statistics unavailable.\n");
    return;
  }
  console_puts("USB downstream change events:\n");
  console_printf("  Recorded  : %u\n", stats.recorded);
  console_printf("  Consumed  : %u\n", stats.consumed);
  console_printf("  Dropped   : %u\n", stats.dropped);
  console_printf("  Queued    : %u\n", (unsigned int)stats.queued);
  console_printf("  Acked     : %u\n", stats.acknowledgements);
  console_printf("  Errors    : %u\n", stats.errors);
  console_printf("  Failed    : %s\n", stats.failed ? "Yes" : "No");
  if (stats.failed)
    console_printf("  Error port: %u\n", (unsigned int)stats.last_error_port);
}

void cmd_usb_changes_dump(void) {
  usb_change_event_t event = {0};
  unsigned int count = 0U;
  console_puts("USB retained downstream changes:\n");
  while (usb_change_read(&event)) {
    console_printf( "  #%u port %u: status 0x%04x, change 0x%04x\n",
        event.sequence, (unsigned int)event.port,
        (unsigned int)event.status, (unsigned int)event.change);
    count++;
  }
  if (count == 0U)
    console_puts("  No queued events.\n");
  usb_change_stats_t stats = {0};
  console_printf("  Records read: %u\n", count);
  if (usb_change_get_stats(&stats))
    console_printf("  Queued now  : %u\n", (unsigned int)stats.queued);
}

void cmd_usb_hubirq(void) {
  xhci_hub_notify_info_t info = {0};
  if (!xhci_hub_notify_get_info(&info)) {
    console_puts("Hub notification receiver not started.\n");
    return;
  }
  console_printf("Hub interrupt receiver:\n");
  console_printf("  State       : %u\n", (unsigned int)info.state);
  console_printf("  Slot        : %u\n", (unsigned int)info.slot_id);
  console_printf("  Endpoint DCI: %u\n", (unsigned int)info.endpoint_id);
  console_printf("  Completion  : %u\n", (unsigned int)info.completion_code);
  console_printf("  Length      : %u\n", (unsigned int)info.length);
  console_printf("  Changes     : 0x%04x\n", (unsigned int)info.changes);
  console_printf("  Notifications: %u\n", (unsigned int)info.notifications);
  console_printf("  Ring wraps   : %u\n", (unsigned int)info.ring_wraps);
}

void cmd_usb_auto_status(void) {
  usb_auto_enum_info_t info = {0};
  if (!usb_auto_enum_get_info(&info)) {
    console_puts("USB auto enumeration unavailable.\n");
    return;
  }
  console_puts("USB automatic enumeration:\n");
  console_printf("  Enabled    : %s\n", info.enabled ? "Yes" : "No");
  console_printf("  Pending    : %s\n", info.pending ? "Yes" : "No");
  console_printf("  Attempts   : %u\n", (unsigned int)info.attempts);
  console_printf("  Successful : %u\n", (unsigned int)info.successes);
  console_printf("  Failed     : %u\n", (unsigned int)info.failures);
  if (info.last_result_valid)
    console_printf("  Last result: %u\n", (unsigned int)info.last_result);
  else
    console_puts("  Last result: none\n");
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

void cmd_usb_resources(void) {
  xhci_resource_info_t info = {0};
  if (!xhci_resource_get_info(&info)) {
    console_puts("xHCI resource census unavailable.\n");
    return;
  }
  console_puts("xHCI resource census:\n");
  console_printf("  Downstream contexts : %u / %u owned\n",
      info.downstream_owned, info.downstream_capacity);
  console_printf("  Free contexts       : %u\n", info.downstream_free);
  console_printf("  Assigned slots      : %u\n", info.assigned_slots);
  console_printf("  Pending slots       : %u\n", info.pending_slots);
  console_puts("  DMA allocations (pages):\n");
  console_printf("    Controller        : %u\n",
      (unsigned int)info.controller_dma_pages);
  console_printf("    Internal hub      : %u\n",
      (unsigned int)info.hub_dma_pages);
  console_printf("    Downstream        : %u\n",
      (unsigned int)info.downstream_dma_pages);
  console_printf("  Active waiters      : %u / %u\n",
      info.active_waiters, info.waiter_capacity);
  console_printf("    Peak active       : %u\n", info.waiter_high_water);
  console_printf("    Command reserve   : %u\n", info.command_waiter_reserve);
  console_printf("    Capacity rejected : %u\n",
      (unsigned int)info.waiter_capacity_rejections);
  console_printf("    Duplicate rejected: %u\n",
      (unsigned int)info.waiter_duplicate_rejections);
  console_printf("    Invalid rejected  : %u\n",
      (unsigned int)info.waiter_invalid_rejections);
  console_printf("    Completed         : %u\n", info.completed_waiters);
  console_printf("    Command           : %u\n", info.command_waiters);
  console_printf("    Internal hub      : %u\n", info.hub_waiters);
  console_printf("    Downstream        : %u\n", info.downstream_waiters);
  console_printf("    Orphaned          : %u\n", info.orphan_waiters);
  console_printf("  Controller running  : %s\n",
      info.controller_running ? "Yes" : "No");
  console_printf("  Command outstanding : %s\n",
      info.command_outstanding ? "Yes" : "No");
  console_printf("  Command ring failed : %s\n",
      info.command_ring_failed ? "Yes" : "No");
  console_printf("  Event dispatch fault: %s\n",
      info.dispatch_failed ? "Yes" : "No");
}

void cmd_usb_auto(const char *args) {
  if (console_arg_end(args)) {
    cmd_usb_auto_status();
    return;
  }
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
  if (console_arg_command(&args, "status")) {
    cmd_usb_auto_status();
    return;
  }
  if (console_arg_command(&args, "ports")) {
    cmd_usb_auto_ports();
    return;
  }
  console_puts("Usage: usb auto [on|off|status|ports]\n");
}

