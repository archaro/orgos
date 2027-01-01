#include "process_limits.h"
#include <stdint.h>
#include <stdbool.h>

#include "board.h"
#include "mailbox.h"
#include "timer.h"
#include "fdt.h"
#include "physmem.h"
#include "gic.h"
#include "execution_watchdog.h"
#include "startup_observations.h"
#include "memory_information.h"
#include "system_information.h"
#include "system_control.h"
#include "irq.h"
#include "mmu.h"
#include "kernel_status.h"
#include "page.h"
#include "pcie.h"
#include "xhci.h"
#include "usb.h"
#include "usb_hub.h"
#include "uart.h"
#include "console_output.h"
#include "el0_context.h"
#include "console_session.h"
#include "application_image.h"
#include "application.build.h"
#include "kernel_map.h"
#include "kernel_roots.h"
#include "foreground_timing.h"
#include "scheduler.h"
#include "terminal.h"
#include "development.h"

#define UART_BAUD 115200U

// Absolute linker values: byte counts and physical reservation bounds.
// Taking their numeric value does not access an object at that address.
extern char __kernel_code_bytes[], __kernel_data_bytes[];
extern char __image_phys_start[], __image_phys_end[];

static void memory_value(const char *label, uint64_t bytes) {
  console_printf("  %s: %llu bytes\n", label, (unsigned long long)bytes);
}

static void kernel_memory_report(void) {
  uint64_t code = (uintptr_t)__kernel_code_bytes;
  uint64_t data = (uintptr_t)__kernel_data_bytes;
  uint64_t reserved = (uintptr_t)__image_phys_end -
      (uintptr_t)__image_phys_start;
  console_printf("\nEmbedded application catalogue: %u images\n",
      application_catalogue_count());
  console_puts("\nKernel memory:\n");
  memory_value("Code used        ", code);
  memory_value("Data used        ", data);
  memory_value("Total linked use ", code + data);
  memory_value("Image reservation", reserved);
  memory_value("Supported image end", KERNEL_IMAGE_LIMIT);
  memory_value("Image headroom", KERNEL_IMAGE_LIMIT -
      (uintptr_t)__image_phys_end);
  unsigned int blocks = kernel_image_blocks((uintptr_t)__image_phys_end);
  memory_value("Protected blocks", blocks);
  memory_value("Protected end", blocks * KERNEL_IMAGE_BLOCK_SIZE);
  memory_value("Reserved table pages", KERNEL_BOOT_TABLE_PAGES +
      KERNEL_UPPER_TABLE_CAPACITY + 1);
  const mmu_address_space_t *upper=mmu_high_address_space();
  kernel_roots_t *roots=kernel_roots_current();
  memory_value("Active upper tables",upper ? upper->table_count : 0);
  memory_value("Registered TTBR0 roots",roots ? roots->count : 0);
  memory_value("Reservation overhead", reserved - code - data);
  uint64_t payloads=0;
  for (unsigned int n=0;n<application_catalogue_count();n++) {
    const application_t *application=application_catalogue_at(n);
    const application_image_t *image=&application->image;
    console_printf("  Image %s (selector %u):\n",application->name,
        (unsigned int)application->selector);
    memory_value("code",image->text.end-image->text.start);
    memory_value("constants",image->constants.end-image->constants.start);
    memory_value("template",image->data_size);
    memory_value("BSS",image->bss.end-image->bss.start);
    memory_value("payload",image->payload_size);
    payloads+=image->payload_size;
  }
  uint64_t storage=(uintptr_t)__application_storage_end-
      (uintptr_t)__application_storage_start;
  memory_value("Aggregate image storage",storage);
  memory_value("Inter-image padding",storage-payloads);
  user_space_accounting_t user;
  bool user_valid=user_space_get_accounting(&user);
  memory_value("Fixed process/factory metadata (linked subset)",user.metadata_bytes);
  if (user_valid) {
    memory_value("User allocation pages",user.pages);
    memory_value("Live/retained process pages",user.live_pages+user.retained_pages);
    memory_value("Quarantined user pages",user.quarantined_pages);
    memory_value("Unadmitted user pages",user.unadmitted_pages);
  }
  memory_value("Application descriptor", application_catalogue_count()*sizeof(application_t));
  page_stats_t pages;
  if (!page_get_stats(&pages)) {
    console_puts("  Runtime allocation statistics unavailable.\n");
    return;
  }
  uint64_t runtime = pages.allocated_pages * (uint64_t)PAGE_SIZE;
  memory_value("Runtime allocated", runtime);
  memory_value("Total allocated  ", reserved + runtime);
  console_puts("  Linked data includes permanent tables, metadata and kernel stack.\n");
}

static unsigned int current_el(void) {
  uint64_t value;

  __asm__ volatile(
    "mrs %0, CurrentEL"
    : "=r"(value)
  );

  return (unsigned int)((value >> 2) & 3U);
}

static _Noreturn void boot_halt(const char *reason) {
  console_printf("FAILED (%s).\n", reason);
  console_puts("System halted.\n");

  __asm__ volatile("msr daifset, #0xf" ::: "memory");

  for (;;)
    __asm__ volatile("wfe");
}

static bool pcie_subsystem_init(void) {
  // Establish the PCIe link to the VL805.
  console_puts("\nInitialising PCIe... ");

  uint64_t link_started = timer_now_us();
  pcie_init_result_t pcie_result = pcie_init_link();
  uint64_t link_elapsed = timer_now_us() - link_started;
  switch (pcie_result) {
    case PCIE_INIT_OK:
      console_printf("Link established (%llu ms).\n",
          (unsigned long long)(link_elapsed / 1000ULL));
      break;
    case PCIE_INIT_ALREADY_UP:
      console_puts("Link already active.\n");
      break;
    case PCIE_INIT_NOT_ROOT_COMPLEX:
      console_puts("Failed: not in root-complex mode.\n");
      break;
    case PCIE_INIT_LINK_TIMEOUT:
      console_puts("Failed: link timeout.\n");
      break;
  }

  if (pcie_result != PCIE_INIT_OK && pcie_result != PCIE_INIT_ALREADY_UP)
    return false;

  // Configure the VL805's PCI resources.
  console_puts("Configuring VL805 PCI resources... ");
  pcie_map_result_t map_result = pcie_map_xhci();
  switch (map_result) {
    case PCIE_MAP_OK:
      console_puts("OK.\n");
      break;
    case PCIE_MAP_LINK_DOWN:
      console_puts("Failed: PCIe link down.\n");
      break;
    case PCIE_MAP_BUS_FAILED:
      console_puts("Failed: PCIe bus configuration.\n");
      break;
    case PCIE_MAP_WRONG_DEVICE:
      console_puts("Failed: unexpected PCIe device.\n");
      break;
    case PCIE_MAP_BAD_BAR:
      console_puts("Failed: unexpected BAR type.\n");
      break;
    case PCIE_MAP_VERIFY_FAILED:
      console_puts("Failed: BAR verification error.\n");
      break;
  }
  if (map_result != PCIE_MAP_OK)
    return false;

  // Establish the inbound PCIe DMA aperture.
  console_puts("Configuring PCIe inbound DMA... ");
  if (!pcie_dma_init()) {
    console_puts("FAILED.\n");
    return false;
  }
  console_puts("OK.\n");

  // Determine whether the VL805 needs its firmware
  // reloaded after PCIe initialisation.
  xhci_state_t state;
  if (!xhci_get_state(&state)) {
    console_puts("VL805 state unavailable.\n");
    return false;
  }

  bool needs_firmware = (state.status & (1U << 11)) != 0;
  mailbox_diagnostic_t diagnostic = {0};
  bool acknowledged = true;

  if (needs_firmware) {
    console_puts("Initialising VL805 firmware... ");

    uint16_t command;
    if (!pcie_xhci_get_command(&command) || (command & (1U << 2))) {
      console_puts("FAILED (invalid PCI state).\n");
      return false;
    }

    // Raspberry Pi 4B: bus 1, device 0, function 0.
    acknowledged = mailbox_notify_xhci_reset( 0x00100000U, &diagnostic);

    // Verify that the firmware has left the controller
    // ready and halted.
    xhci_readiness_t readiness;
    if (!xhci_check_readiness(&readiness) ||
        !readiness.ready || !readiness.halted) {
      console_puts("FAILED (controller not ready).\n");
      return false;
    }

    uint32_t version;
    if (!pcie_xhci_get_firmware_version(&version) || version == 0U) {
      console_puts("FAILED (firmware version).\n");
      return false;
    }
  }

  // Verify that firmware loading has not altered
  // the VL805's PCI BAR assignment.
  if (!pcie_xhci_bar_valid()) {
    console_puts("FAILED (VL805 BAR mapping).\n");
    return false;
  }

  // Allow the VL805 to settle following firmware
  // initialisation before resetting the controller.
  timer_delay_ms(100);

  if (!pcie_xhci_enable_bus_master()) {
    console_puts("FAILED (enabling bus mastering).\n");
    return false;
  }

  uint16_t final_command = 0;
  if (!pcie_xhci_get_command(&final_command) ||
      !(final_command & (1U << 2))) {
    console_puts("FAILED (bus mastering not enabled).\n");
    return false;
  }

  if (!pcie_xhci_bar_valid()) {
    console_puts("FAILED (VL805 BAR mapping changed).\n");
    return false;
  }

  if (needs_firmware) {
    if (acknowledged) {
      console_puts("OK.\n");
    } else {
      console_puts("OK (mailbox anomaly).\n");
      console_printf("  Mailbox result : %u\n",
          (unsigned int)diagnostic.result);
      console_printf("  Response seen  : %s\n",
          diagnostic.response_received ? "Yes" : "No");
      if (diagnostic.response_received) {
        console_printf("  Response code  : %u\n", diagnostic.response_code);
        console_printf("  Tag length     : %u\n", diagnostic.tag_length);
      }
    }
  } else {
    console_puts("VL805 firmware already initialised.\n");
  }

  // Reset the halted xHCI controller with PCI bus
  // mastering enabled, before installing OrgOS DMA
  // structures.
  console_puts("Resetting xHCI controller... ");
  xhci_reset_info_t reset = {0};
  xhci_reset_result_t reset_result = xhci_reset(&reset);
  if (reset_result != XHCI_RESET_OK) {
    console_printf( "FAILED (%u, cmd 0x%08x, sts 0x%08x).\n",
        (unsigned int)reset_result, reset.command_after, reset.status_after);
    console_printf("  Reset elapsed: %llu us\n",
        (unsigned long long)reset.reset_elapsed_us);
    return false;
  }
  console_puts("OK.\n");

  // Disable bus mastering before installing the
  // persistent xHCI DMA structures.
  console_puts("Restoring PCI state: ");
  if (!pcie_xhci_disable_bus_master()) {
    console_puts("FAILED (bus mastering).\n");
    return false;
  }

  uint16_t post_reset_command;
  if (!pcie_xhci_get_command(&post_reset_command) ||
      (post_reset_command & (1U << 2))) {
    console_puts("FAILED (PCI command).\n");
    return false;
  }

  xhci_readiness_t post_reset;
  if (!xhci_check_readiness(&post_reset) ||
      !post_reset.ready || !post_reset.halted) {
    console_puts("FAILED (controller state).\n");
    return false;
  }
  console_puts("OK.\n");
  return true;
}

static bool boot_usb_start(void) {
  if (!pcie_subsystem_init()) {
    console_puts("\nUNABLE TO INITIALISE PCIE BUS!\n");
    return false;
  }

  console_puts("Configuring USB subsystem... ");
  xhci_configure_info_t configure = {0};
  xhci_configure_result_t configure_result = xhci_configure(&configure);
  if (configure_result != XHCI_CONFIGURE_OK) {
    console_printf("FAILED (configuration result %u).\n",
        (unsigned int)configure_result);
    return false;
  }
  console_puts("OK.\n");

  console_puts("Starting USB subsystem... ");
  xhci_start_info_t start = {0};
  xhci_start_result_t start_result = xhci_start(&start);
  if (start_result != XHCI_START_OK) {
    console_printf("FAILED (start result %u).\n", (unsigned int)start_result);
    return false;
  }
  console_puts("OK.\n");

  console_puts("Enumerating internal USB hub... ");
  usb_init_info_t usb = {0};
  usb_init_result_t usb_result = usb_init(&usb);
  if (usb_result != USB_INIT_OK) {
    console_printf("FAILED (stage %u, detail 0x%u).\n",
        (unsigned int)usb_result, (unsigned int)usb.detail);
    return false;
  }
  console_printf("OK (address %u).\n", (unsigned int)usb.address);

  console_puts("Configuring internal USB hub... ");
  usb_hub_init_info_t hub = {0};
  usb_hub_init_result_t hub_result = usb_hub_init(&hub);
  if (hub_result != USB_HUB_INIT_OK) {
    console_printf("FAILED (result %u, detail %u).\n",
        (unsigned int)hub_result, (unsigned int)hub.detail);
    return false;
  }
  console_printf("OK (%u ports).\n", (unsigned int)hub.ports);

  console_puts("Scanning downstream USB ports... ");
  usb_hub_scan_info_t scan = {0};
  usb_hub_result_t scan_result = usb_hub_scan(&scan);
  if (scan_result != USB_HUB_OK) {
    console_printf("FAILED (port %u, result %u).\n",
        (unsigned int)scan.failed_port, (unsigned int)scan_result);
    return false;
  }
  console_printf("OK (connected mask 0x%04x).\n",
      (unsigned int)scan.connected);

  if (!usb_auto_enum_ports_seed(scan.ports, scan.connected)) {
    console_puts("USB port request seeding failed.\n");
    return false;
  }

  console_puts("Starting hub notifications... ");
  xhci_hub_notify_result_t notify_result = xhci_hub_notify_start();
  if (notify_result != XHCI_HUB_NOTIFY_OK) {
    console_printf("FAILED (%u).\n", (unsigned int)notify_result);
    return false;
  }
  console_puts("OK.\n");

  // Use MSI-assisted event dispatch for normal USB
  // operation. Downstream device enumeration occurs
  // later, through the foreground USB service loop.
  //
  // Interrupt setup failure is not a controller
  // failure: retain polling as the safe alternative.
  console_puts("Enabling USB MSI interrupts... ");
  if (!development_msi_boot_enabled())
    console_puts("Disabled by trusted development procedure.\n");
  else if (usb_msi_mode_set(true))
    console_puts("OK.\n");
  else
    console_puts("Unavailable (using polling).\n");

  return true;
}

void main(void) {
  uint32_t clock_hz = 0;
  bool clock_ok;

  // Record the time that the OS actually starts
  timer_init();

  // Ask the firmware for the UART clock
  clock_ok = mailbox_get_clock_rate(
      MAILBOX_CLOCK_UART, &clock_hz);
  uint32_t firmware_uart_hz = clock_ok ? clock_hz : 0;

  // A sensible fallback, just in case
  if (!clock_ok)
    clock_hz = 48000000U;

  uart_init(clock_hz, UART_BAUD);

  console_puts("\nWelcome to OrgOS\n");
  console_puts("----------------\n");

  uint32_t board_revision = 0U;
  bool board_ok = mailbox_get_board_revision(&board_revision);
  if (board_ok && (board_revision & (1U << 23)) &&
      ((board_revision >> 4) & 0xffU) == 0x11U) {
    console_printf("Hardware: Raspberry Pi 4 Model B (rev 0x%08x, EL%u)\n",
        board_revision, current_el());
  } else if (board_ok) {
    console_printf("Hardware: board rev 0x%08x, EL%u\n",
        board_revision, current_el());
  } else {
    console_printf("Hardware: unknown board, EL%u\n", current_el());
  }

  if (!clock_ok)
    console_puts("UART: firmware clock query failed; using fallback.\n");

  // Validate and relocate the firmware-supplied Device Tree before
  // replacing the provisional upper map. Both steps are required by the
  // physical-memory inventory built from our kernel-owned FDT copy.
  console_puts("\nFirmware Device Tree... ");
  if (!fdt_init())
    boot_halt("FDT validation");
  if (!fdt_relocate())
    boot_halt("FDT relocation");
  console_puts("OK (relocated).\n");

  // Discover the firmware-reported ARM memory region
  // before constructing the EL1 translation tables.
  // At this point:
  //   - The bootstrap upper map and caches are active.
  //   - TTBR0 is already the empty kernel root.
  //   - UART is available for diagnostics.
  //   - CPU interrupts remain masked.
  uint32_t arm_base = 0U;
  uint32_t arm_size = 0U;
  bool memory_ok = mailbox_get_arm_memory(&arm_base, &arm_size);
  startup_observations_record(board_ok, board_revision,
      memory_ok, arm_base, arm_size, clock_ok, firmware_uart_hz, clock_hz);
  uint32_t installed_mib = board_ok ? board_ram_mib(board_revision) : 0U;
  console_puts("Memory: ");
  if (installed_mib)
    console_printf("%u MiB installed", installed_mib);
  else
    console_puts("installed RAM unknown");
  if (memory_ok) {
    console_printf(", %u MiB ARM low\n", arm_size / (1024U * 1024U));
  } else {
    console_puts(", ARM low memory query FAILED\n");
  }

  // Build our physical-memory inventory before
  // constructing the translation tables.
  // The FDT has already been relocated into
  // kernel-owned high memory under the provisional upper map.
  console_puts("Building physical memory map... ");
  if (!physmem_init())
    boot_halt("physical memory map");
  console_puts("OK.\n");

  // The MMU requires valid memory information.
  // A failed initialization is fatal, because
  // later subsystems will depend on translation.
  console_puts("Initialising MMU... ");
  if (!memory_ok)
    boot_halt("memory information");
  if (!mmu_init(physmem_get_map()))
    boot_halt(mmu_init_error());
  console_puts("OK (high kernel; user-only TTBR0).\n");

  // Now we have the physical memory map and the MMU is configured,
  // it is time to initialise the physical page allocator.
  console_puts("Initialising page allocator... ");
  if (!page_init(physmem_get_map()))
    boot_halt("page allocator");
  memory_information_init();
  system_information_init();
  console_puts("OK.\n");

  // Initialise interrupt delivery.
  // High VBAR_EL1 was validated/installed during mmu_init.
  // The CPU's IRQ mask is still set.
  gic_init();
  if (!execution_watchdog_init())
    console_puts("Application execution timer unavailable; EL0 applications disabled.\n");

  // Enable UART0 at the interrupt controller.
  gic_enable_irq(GIC_IRQ_UART0);

  // Enable receive interrupts at the UART itself.
  uart_enable_rx_irq();

  // Ensure device configuration is complete before
  // permitting the processor to accept IRQs.
  __asm__ volatile("dsb sy\nisb" ::: "memory");

  // Unmask IRQs at the processor.
  // DAIFClr #2 clears the I bit (IRQ mask).
  // Other exception masks remain unchanged.
  __asm__ volatile("msr daifclr, #2\nisb" ::: "memory");

  // USB failure is non-fatal. The console remains
  // available even if the controller cannot start.
  development_prepare();
  bool usb_ready = boot_usb_start();
  if (!usb_ready)
    console_puts("USB startup incomplete; console remains available.\n");

  // Snapshot kernel-owned RAM after boot allocations. Downstream USB
  // enumeration and further allocations occur in the foreground loop.
  kernel_memory_report();
  console_session_boot(APPLICATION_BOOT_CONSOLE);
  for (;;) {
    kernel_observe(&kernel_foreground_observation);
    foreground_timing_token_t sample = foreground_timing_begin();
    usb_service();
    foreground_timing_end(FOREGROUND_USB, sample);
    sample = foreground_timing_begin();
    el0_context_reclaim_step();
    foreground_timing_end(FOREGROUND_RECLAIM, sample);
    sample = foreground_timing_begin();
    system_control_step();
    development_step();
    if (!el0_context_deadlines_step())
      exception_panic(4,0,(uintptr_t)el0_context_deadlines_step,0,5);
    foreground_timing_end(FOREGROUND_CONTROL, sample);
    sample = foreground_timing_begin();
    console_session_step();
    foreground_timing_end(FOREGROUND_SESSION, sample);
    scheduler_result_t dispatch = {.state=SCHEDULER_IDLE};
    if (development_scheduler_enabled()) {
      sample = foreground_timing_begin();
      dispatch = scheduler_step();
      if (dispatch.state == SCHEDULER_KERNEL_FAILED)
        exception_panic(4,0,(uintptr_t)scheduler_step,0,5);
      console_session_dispatched(&dispatch);
      foreground_timing_end(FOREGROUND_SCHEDULE, sample);
    }
    // Runnable applications get another opportunity after ordinary servicing.
    // Pace an idle/deferred population only when no immediate work is known.
    if ((dispatch.state == SCHEDULER_IDLE || dispatch.state == SCHEDULER_DEFERRED) &&
        !usb_service_work_pending() && !system_control_work_pending() &&
        !console_session_work_pending()) {
      sample = foreground_timing_begin();
      uint64_t delay_us=el0_context_idle_delay_us(1000U);
      if (delay_us) timer_delay_us(delay_us);
      foreground_timing_end(FOREGROUND_DELAY, sample);
    }
  }
}
