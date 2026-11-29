#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#include "console.h"
#include "console_args.h"
#include "console_commands.h"
#include "timer.h"
#include "gic.h"
#include "irq.h"
#include "pcie.h"
#include "xhci.h"
#include "usb.h"

static void cmd_pci_dma_test(void) {
  static const struct {
    uint64_t physical;
    uint64_t length;
    uint64_t expected;
    bool valid;
  } tests[] = {
    { 0x00000000ULL, 4096, 0x100000000ULL, true },
    { 0x00001000ULL, 4096, 0x100001000ULL, true },
    { 0x3B000000ULL, 4096, 0x13B000000ULL, true },
    { 0xBFFFF000ULL, 4096, 0x1BFFFF000ULL, true },
    { 0xBFFFF000ULL, 4097, 0, false },
    { 0xC0000000ULL, 4096, 0, false },
    { 0xFFFFFFFFULL, 4096, 0, false },
    { 0x00001000ULL, 0, 0, false },
    { 0x00001000ULL, UINT64_MAX, 0, false }
  };

  unsigned int passed = 0;
  unsigned int failed = 0;
  console_puts("PCIe DMA address translation self-test (no DMA transfer):\n");
  for (unsigned int i = 0;
       i < sizeof(tests) / sizeof(tests[0]); i++) {
    uint64_t result = 0;
    bool success = pcie_phys_to_dma(
        tests[i].physical, tests[i].length, &result);
    bool correct = success == tests[i].valid;
    if (success && tests[i].valid)
      correct = result == tests[i].expected;
    console_puts("  Test ");
    console_putu32(i + 1);
    console_puts(": ");
    console_puts(correct ? "PASS\n" : "FAIL\n");
    if (correct)
      passed++;
    else
      failed++;
  }
  // A NULL output pointer must always be rejected.
  if (!pcie_phys_to_dma(0x1000, 4096, NULL))
    passed++;
  else
    failed++;
  console_puts("\nPassed: ");
  console_putu32(passed);
  console_puts("\nFailed: ");
  console_putu32(failed);
  console_putc('\n');
  console_puts("\nResult: ");
  console_puts(failed == 0 ?  "ALL TESTS PASSED\n" : "TEST FAILED\n");
}

static void cmd_pci_dma(void) {
  pcie_dma_info_t info;

  if (!pcie_dma_probe(&info)) {
    console_puts("PCIe DMA registers unavailable.\n");
    return;
  }

  console_puts("BCM2711 PCIe inbound DMA configuration:\n");
  console_puts("  MISC_CTRL   : 0x");
  console_puthex(info.misc_ctrl, 8);
  console_putc('\n');
  console_puts("  BAR2 low    : 0x");
  console_puthex(info.bar2_lo, 8);
  console_putc('\n');
  console_puts("  BAR2 high   : 0x");
  console_puthex(info.bar2_hi, 8);
  console_putc('\n');
  console_puts("  BAR3 low    : 0x");
  console_puthex(info.bar3_lo, 8);
  console_putc('\n');
  console_puts("  Endian ctrl : 0x");
  console_puthex(info.endian_ctrl, 8);
  console_putc('\n');
  console_puts("\n");
  console_puts("  BAR2 size encoding : ");
  console_putu32(info.bar2_lo & 0x1fU);
  console_putc('\n');
  console_puts("  SCB0 size encoding : ");
  console_putu32((info.misc_ctrl >> 27) & 0x1fU);
  console_putc('\n');
  console_puts("\n  BAR1 low    : 0x");
  console_puthex(info.bar1_lo, 8);
  console_puts("\n  BAR1 high   : 0x");
  console_puthex(info.bar1_hi, 8);
  uint32_t size_code = info.bar1_lo & 0x1fU;
  console_printf("\n  BAR1 size encoding : %u\n", size_code);
  if (size_code == 0U) {
    console_puts("  BAR1 window        : Disabled\n");
  } else if (size_code <= 21U || size_code >= 28U) {
    unsigned int shift = size_code <= 21U ?
        size_code + 15U : size_code - 28U + 12U;
    uint64_t base = ((uint64_t)info.bar1_hi << 32) |
        (info.bar1_lo & ~0x1fU);
    console_puts("  BAR1 PCIe base     : 0x");
    console_puthex64(base);
    console_printf("\n  BAR1 aperture bytes: %llu\n",
        (unsigned long long)(1ULL << shift));
  } else {
    console_puts("  BAR1 window        : Unknown size encoding\n");
  }
  console_puts("\n");
  console_puts("  Note: Inbound DMA configuration is read-only here.\n");
}

static void cmd_pci_interrupts(void) {
  pcie_xhci_interrupt_info_t info = {0};
  if (!pcie_xhci_get_interrupt_info(&info)) {
    console_puts("PCIe interrupt inspection failed.\n");
    return;
  }
  console_puts("VL805 PCI interrupt capabilities:\n");
  console_printf("  Interrupt line : 0x%02x\n",
      (unsigned int)info.interrupt_line);
  console_printf("  Interrupt pin  : %u\n", (unsigned int)info.interrupt_pin);
  console_printf("  Capability list: %s\n",
      info.capabilities_present ? "Present" : "Absent");
  console_printf("  Capabilities   : %u\n", info.capabilities_scanned);
  console_puts("\nMSI:\n");
  console_printf("  Supported      : %s\n", info.msi_present ? "Yes" : "No");
  if (info.msi_present) {
    console_printf("  Offset         : 0x%02x\n",
        (unsigned int)info.msi_offset);
    console_printf("  Control        : 0x%04x\n",
        (unsigned int)info.msi_control);
    console_printf("  Enabled        : %s\n",
        info.msi_enabled ? "Yes" : "No");
    console_printf("  64-bit address : %s\n", info.msi_64bit ? "Yes" : "No");
  }
  console_puts("\nMSI-X:\n");
  console_printf("  Supported      : %s\n",
      info.msix_present ? "Yes" : "No");
  if (info.msix_present) {
    console_printf("  Offset         : 0x%02x\n",
        (unsigned int)info.msix_offset);
    console_printf("  Control        : 0x%04x\n",
        (unsigned int)info.msix_control);
    console_printf("  Enabled        : %s\n",
        info.msix_enabled ? "Yes" : "No");
    console_printf("  Function masked: %s\n",
        info.msix_masked ? "Yes" : "No");
  }
  console_puts("\nNo interrupt configuration was changed.\n");
}

static void cmd_pci_msi_host(void) {
  pcie_msi_host_info_t info = {0};
  if (!pcie_msi_host_probe(&info)) {
    console_puts("PCIe MSI host registers unavailable.\n");
    return;
  }
  console_puts("BCM2711 PCIe MSI receiver:\n");
  console_printf("  Revision       : 0x%08x\n", info.revision);
  console_printf("  Target low     : 0x%08x\n", info.target_lo);
  console_printf("  Target high    : 0x%08x\n", info.target_hi);
  console_printf("  Data config    : 0x%08x\n", info.data_config);
  console_printf("  Pending status : 0x%08x\n", info.interrupt_status);
  console_printf("  Receiver enable: %s\n",
      (info.target_lo & 1U) ? "Yes" : "No");
}

// Shared setup for complete tests; no standalone partial configuration.
static bool prepare_msi_receiver(void) {
  pcie_msi_prepare_result_t result = pcie_msi_host_prepare();
  if (result == PCIE_MSI_PREPARE_OK) return true;
  const char *reason;
  switch (result) {
    case PCIE_MSI_PREPARE_NOT_READY: reason = "PCIe/DMA not ready"; break;
    case PCIE_MSI_PREPARE_UNSUPPORTED_REVISION:
      reason = "unsupported controller revision"; break;
    case PCIE_MSI_PREPARE_ENDPOINT_STATE:
      reason = "unsafe endpoint interrupt state"; break;
    case PCIE_MSI_PREPARE_VERIFY_FAILED:
      reason = "receiver readback mismatch"; break;
    default: reason = "unknown result"; break;
  }
  console_printf("MSI receiver preparation failed: %s (%u).\n",
      reason, (unsigned int)result);
  return false;
}

static void cmd_pci_msi_test(void) {
  pcie_xhci_interrupt_info_t endpoint = {0};
  if (!pcie_xhci_get_interrupt_info(&endpoint) ||
      endpoint.msi_enabled || endpoint.msix_enabled) {
    console_puts("VL805 interrupt state is unsafe for test.\n");
    return;
  }
  if (!prepare_msi_receiver()) return;
  pcie_msi_host_info_t host = {0};
  if (!pcie_msi_host_probe(&host) || !(host.target_lo & 1U) ||
      host.interrupt_status != 0U) {
    console_puts("PCIe MSI receiver is not ready for test.\n");
    return;
  }
  // Preparation leaves interrupt delivery disabled.
  if (!gic_prepare_pcie_msi()) {
    console_puts("GIC MSI route preparation failed.\n");
    return;
  }
  uint32_t before = irq_pcie_msi_count();
  console_puts("Testing software delivery of GIC IRQ 180...\n");
  if (!gic_pcie_msi_test_trigger()) {
    console_puts("Unable to trigger test interrupt.\n");
    return;
  }
  uint64_t started = timer_now_us();
  while (irq_pcie_msi_count() == before &&
      timer_now_us() - started < 100000ULL) {
    timer_delay_ms(1U);
  }
  // Ensure the test leaves interrupt 180 disabled,
  // whether or not the processor received it.
  gic_pcie_msi_test_finish();
  uint32_t after = irq_pcie_msi_count();
  gic_pcie_msi_info_t info = {0};
  bool inspected = gic_get_pcie_msi_info(&info);
  console_printf("  IRQ count before : %u\n", before);
  console_printf("  IRQ count after  : %u\n", after);
  if (inspected) {
    console_printf("  GIC enabled      : %s\n", info.enabled ? "Yes" : "No");
    console_printf("  GIC pending      : %s\n", info.pending ? "Yes" : "No");
  }
  bool passed = after == before + 1U &&
      inspected && !info.enabled && !info.pending;
  console_printf("  Result           : %s\n", passed ? "PASS" : "FAILED");
}

static void cmd_pci_msi_irq(void) {
  console_puts("PCIe MSI interrupt statistics:\n");
  console_printf("  Total IRQs     : %u\n", irq_pcie_msi_count());
  console_printf("  Hardware IRQs  : %u\n", irq_pcie_msi_hardware_count());
  console_printf("  Last MSI status: 0x%08x\n", irq_pcie_msi_last_status());
  usb_msi_notification_info_t notification = {0};
  if (usb_msi_notification_get_info(&notification)) {
    console_puts("\nForeground USB notification tracking:\n");
    console_printf("  IRQ sequence   : %u\n", notification.irq_sequence);
    console_printf("  Last observed  : %u\n", notification.last_observed);
    console_printf("  Notifications  : %u\n", notification.notifications);
    console_printf("  Service passes : %u\n", notification.service_passes);
  }
  gic_pcie_msi_info_t gic = {0};
  if (gic_get_pcie_msi_info(&gic)) {
    console_printf("  GIC enabled    : %s\n", gic.enabled ? "Yes" : "No");
    console_printf("  GIC pending    : %s\n", gic.pending ? "Yes" : "No");
  }
  pcie_msi_host_info_t host = {0};
  if (pcie_msi_host_probe(&host)) {
    console_printf("  Host pending   : 0x%08x\n", host.interrupt_status);
  }
}

static void cmd_pci_msi_repeat_test(void) {
  const unsigned int cycles = 2U;
  uint32_t start = irq_pcie_msi_hardware_count();
  unsigned int completed = 0U;
  bool passed = true;
  console_puts("Testing repeated VL805 MSI delivery...\n");
  // Start with both the MSI receiver and GIC route
  // configured but disabled.
  if (!prepare_msi_receiver()) return;
  if (!gic_prepare_pcie_msi() || !pcie_xhci_msi_program()) {
    console_puts("MSI route/message preparation failed.\n");
    return;
  }
  // These two enables remain set across both No Ops.
  if (!pcie_xhci_msi_set_enabled(true)) {
    console_puts("VL805 MSI enable failed.\n");
    passed = false;
    goto cleanup;
  }
  if (!xhci_msi_test_set_enabled(true)) {
    console_puts("xHCI interrupt enable failed.\n");
    passed = false;
    goto cleanup;
  }
  for (unsigned int i = 0U; i < cycles; i++) {
    uint32_t before = irq_pcie_msi_hardware_count();
    // The previous IRQ must have been fully handled
    // before another MSI can be admitted.
    gic_pcie_msi_info_t gic = {0};
    if (!gic_get_pcie_msi_info(&gic) || gic.enabled || gic.pending) {
      console_puts("GIC not quiescent before rearm.\n");
      passed = false;
      break;
    }
    // The ISR has already masked all receiver vectors.
    // Reopen only vector zero, then GIC delivery.
    if (!pcie_msi_host_unmask_vector0()) {
      console_puts("MSI vector rearm failed.\n");
      passed = false;
      break;
    }
    gic_enable_irq(GIC_IRQ_PCIE_MSI);
    // Detect an unexpected notification that arrives
    // before we submit the next command.
    if (irq_pcie_msi_hardware_count() != before) {
      console_puts("Unexpected MSI during rearm.\n");
      passed = false;
      break;
    }
    xhci_noop_info_t noop = {0};
    xhci_noop_result_t result = xhci_noop(&noop);
    // A completion can precede its moderated MSI.
    uint64_t started = timer_now_us();
    while (irq_pcie_msi_hardware_count() == before &&
        timer_now_us() - started < 100000ULL) {
      timer_delay_ms(1U);
    }
    uint32_t after = irq_pcie_msi_hardware_count();
    bool correct = result == XHCI_NOOP_OK &&
        noop.completion_code == XHCI_COMPLETION_SUCCESS &&
        after == before + 1U && irq_pcie_msi_last_status() == 1U;
    console_printf("  Cycle %u:\n", i + 1U);
    console_printf("    No Op result : %u\n", (unsigned int)result);
    console_printf("    Completion   : %u\n",
        (unsigned int)noop.completion_code);
    console_printf("    Hardware IRQ : %u -> %u\n", before, after);
    console_printf("    MSI status   : 0x%08x\n", irq_pcie_msi_last_status());
    console_printf("    Result       : %s\n", correct ? "PASS" : "FAILED");
    if (!correct) {
      passed = false;
      break;
    }
    completed++;
  }
cleanup:
  // Stop interrupt generation before closing the
  // receiver and GIC routes.
  bool xhci_off = xhci_msi_test_set_enabled(false);
  bool pci_off = pcie_xhci_msi_set_enabled(false);
  gic_pcie_msi_test_finish();
  pcie_msi_host_irq_quiesce();
  pcie_msi_host_info_t host = {0};
  gic_pcie_msi_info_t gic = {0};
  pcie_xhci_interrupt_info_t endpoint = {0};
  bool inspected = pcie_msi_host_probe(&host) &&
      gic_get_pcie_msi_info(&gic) && pcie_xhci_get_interrupt_info(&endpoint);
  bool disarmed = xhci_off && pci_off && inspected && !gic.enabled &&
      !gic.pending && !endpoint.msi_enabled && host.interrupt_status == 0U;
  uint32_t finish = irq_pcie_msi_hardware_count();
  console_printf("\n  Completed      : %u of %u\n", completed, cycles);
  console_printf("  Total hardware : %u -> %u\n", start, finish);
  console_printf("  Disarmed       : %s\n", disarmed ? "Yes" : "NO");
  bool success = passed && completed == cycles &&
      finish == start + cycles && disarmed;
  console_printf("  Overall result : %s\n", success ? "PASS" : "FAILED");
  if (!disarmed)
    console_puts("WARNING: Interrupt disarming failed.\n");
  else
    console_puts("Continuous MSI remains disabled; use pci msi mode on.\n");
}

static void cmd_pci_msi_mode_status(void) {
  usb_msi_mode_info_t info = {0};
  if (!usb_msi_mode_get_info(&info)) {
    console_puts("MSI mode information unavailable.\n");
    return;
  }
  console_puts("Experimental continuous MSI mode:\n");
  console_printf("  Enabled       : %s\n", info.enabled ? "Yes" : "No");
  console_printf("  Faulted       : %s\n", info.faulted ? "Yes" : "No");
  console_printf("  Disarm failed: %s\n", info.disarm_failed ? "Yes" : "No");
  console_printf("  USB available: %s\n",
      usb_service_available() ? "Yes" : "No");
  console_printf("  Last rearmed  : %u\n", info.last_rearmed);
  console_printf("  Rearms        : %u\n", info.rearms);
  console_printf("  Failures      : %u\n", info.failures);
  console_printf("  Hardware IRQs : %u\n", irq_pcie_msi_hardware_count());
  console_printf("  Fault stage   : %u\n", info.fault_stage);
  console_printf("  Fault pending : 0x%08x\n", info.fault_host_pending);
  console_printf("  Pending defers : %u\n", info.pending_deferrals);
  console_printf("  Other vectors  : %u\n", info.unexpected_pending);
  console_puts("\nEvent dispatch scheduling:\n");
  console_printf("  IRQ dispatches     : %u\n", info.irq_dispatches);
  console_printf("  Catchup dispatches : %u\n", info.catchup_dispatches);
  console_printf("  Fallback dispatches: %u\n", info.fallback_dispatches);
  console_printf("  Skipped dispatches : %u\n", info.skipped_dispatches);
  usb_event_dispatch_stats_t dispatch = {0};
  if (usb_event_dispatch_get_stats(&dispatch)) {
    console_puts("\nxHCI event dispatch timing:\n");
    console_printf("  Calls        : %u\n", dispatch.calls);
    console_printf("  Idle         : %u\n", dispatch.idle);
    console_printf("  Progress     : %u\n", dispatch.progress);
    console_printf("  Errors       : %u\n", dispatch.errors);
    console_printf("  Zero-us calls: %u\n", dispatch.zero_us);
    console_puts("  Total time   : "); console_putu64(dispatch.total_us);
    console_puts(" us\n");
    console_puts("  Maximum      : ");
    console_putu64(dispatch.max_us);
    console_puts(" us\n");
    if (dispatch.calls != 0U) {
      uint64_t average = dispatch.total_us / dispatch.calls;
      console_puts("  Mean         : ");
      console_putu64(average);
      console_puts(" us\n");
    }
  }
  console_puts("\nMSI response timing:\n");
  console_printf("  Samples          : %u\n", info.response_samples);
  console_puts("  Total latency    : ");
  console_putu64(info.response_total_us);
  console_puts(" us\n");
  console_puts("  Maximum latency  : ");
  console_putu64(info.response_max_us);
  console_puts(" us\n");
  if (info.response_samples != 0U) {
    console_puts("  Mean latency     : ");
    console_putu64(info.response_total_us / info.response_samples);
    console_puts(" us\n");
  }
  console_puts("\nFallback effectiveness:\n");
  console_printf("  Found work       : %u\n", info.fallback_progress);
  console_printf("  Ring idle        : %u\n", info.fallback_idle);
  xhci_event_latency_stats_t events = {0};
  if (xhci_event_latency_get_stats(&events)) {
    console_puts("\nxHCI event consumption:\n");
    console_printf("  Foreground events : %u\n", events.foreground_events);
    console_printf("  Synchronous events: %u\n", events.synchronous_events);
    console_printf("  Port-wait events  : %u\n", events.port_wait_events);
    console_puts("\nEvent/MSI correlation:\n");
    console_printf("  Matched samples   : %u\n", events.correlated_events);
    console_printf("  Other events      : %u\n", events.uncorrelated_events);
    console_puts("  Maximum delay     : ");
    console_putu64(events.latency_max_us);
    console_puts(" us\n");
    if (events.correlated_events != 0U) {
      console_puts("  Mean delay        : ");
      console_putu64(events.latency_total_us / events.correlated_events);
      console_puts(" us\n");
    }
    console_printf("  Foreground samples: %u\n", events.foreground_samples);
    console_printf("  Synchronous samples: %u\n", events.synchronous_samples);
    console_printf("  Port-wait samples : %u\n", events.port_wait_samples);
    if (events.foreground_samples != 0U) {
      console_puts("  Foreground mean   : ");
      console_putu64(events.foreground_latency_us /
          events.foreground_samples);
      console_puts(" us\n");
    }
    if (events.synchronous_samples != 0U) {
      console_puts("  Synchronous mean  : ");
      console_putu64(events.synchronous_latency_us / events.synchronous_samples);
      console_puts(" us\n");
    }
  }
  console_puts("\nxHCI state at MSI rearm:\n");
  console_printf("  IMAN pending : %u\n", info.rearm_iman_pending);
  console_printf("  EHB busy     : %u\n", info.rearm_ehb_busy);
  console_printf("  Both clear   : %u\n", info.rearm_both_clear);
  console_printf("  Read failures: %u\n", info.rearm_state_failures);
  console_printf("  Last IMAN    : 0x%08x\n", info.last_rearm_iman);
  console_puts("  Last ERDP    : 0x");
  console_puthex64(info.last_rearm_erdp);
  console_putc('\n');
  console_puts("\nPost-rearm event inspection:\n");
  console_printf("  Inspections : %u\n", info.post_rearm_checks);
  console_printf("  Ring idle   : %u\n", info.post_rearm_idle);
  console_printf("  Found work  : %u\n", info.post_rearm_progress);
  console_printf("  Failures    : %u\n", info.post_rearm_failures);
  console_printf("  IRQ changes : %u\n", info.post_rearm_irq_changes);
}

void cmd_pci(const char *args) {
  if (console_arg_word(&args, "msi")) {
    if (console_arg_word(&args, "mode")) {
      if (console_arg_end(args)) {
        cmd_pci_msi_mode_status();
        return;
      }
      if (console_arg_command(&args, "on")) {
        bool ok = usb_msi_mode_set(true);
        console_puts(ok ? "Continuous MSI enabled.\n" :
            "Unable to enable continuous MSI.\n");
        return;
      }
      if (console_arg_command(&args, "off")) {
        bool ok = usb_msi_mode_set(false);
        console_puts(ok ? "Continuous MSI disabled.\n" :
            "MSI disable verification failed.\n");
        return;
      }
      console_puts("Usage: pci msi mode [on | off]\n");
      return;
    }
    if (console_arg_end(args)) {
      cmd_pci_msi_host();
      return;
    }
    const char *probe = args;
    if (console_arg_command(&probe, "irq")) {
      cmd_pci_msi_irq();
      return;
    }
    probe = args;
    bool software = console_arg_command(&probe, "test");
    probe = args;
    bool repeated = console_arg_command(&probe, "repeat-test");
    if (!software && !repeated) {
      console_puts("Usage: pci msi [mode [on | off] | irq | test | "
          "repeat-test]\n");
      return;
    }
    // Admit complete commands before checking the mutation guard. Retired
    // or malformed commands must never prepare hardware, in either mode.
    usb_msi_mode_info_t mode = {0};
    if (!usb_msi_mode_get_info(&mode)) {
      console_puts("MSI mode unavailable; refusing test.\n");
      return;
    }
    if (mode.enabled) {
      console_puts("Disable continuous MSI mode first.\n");
      return;
    }
    if (software) cmd_pci_msi_test();
    else cmd_pci_msi_repeat_test();
    return;
  }
  if (console_arg_word(&args, "interrupts")) {
    if (console_arg_end(args)) {
      cmd_pci_interrupts();
      return;
    }
    console_puts("Usage: pci interrupts\n");
    return;
  }
  if (console_arg_word(&args, "dma")) {
    if (console_arg_command(&args, "test")) {
      cmd_pci_dma_test();
      return;
    }
    if (console_arg_end(args)) {
      cmd_pci_dma();
      return;
    }
    console_puts("Usage: pci [dma [test] | interrupts | msi]\n");
    return;
  }
  if (!console_arg_end(args)) {
    console_puts("Usage: pci [dma [test] | interrupts | msi]\n");
    return;
  }

  pcie_info_t info;
  pcie_probe(&info);

  console_puts("BCM2711 PCIe controller:\n");
  console_puts("  Status      : 0x");
  console_puthex(info.status, 8);
  console_putc('\n');
  console_puts("  Revision    : 0x");
  console_puthex(info.revision, 8);
  console_putc('\n');
  console_puts("  Mode        : ");
  console_puts(info.root_complex ?
      "Root complex\n" : "Not root complex\n");
  console_puts("  Link        : ");
  console_puts(info.link_up ? "Up\n" : "Down\n");
  if (!info.root_complex || !info.link_up) {
    console_puts(
        "\nPCIe host bridge is not ready.\n");
    return;
  }

  console_puts("\nRoot bridge:\n");
  console_puts("  Vendor ID   : 0x");
  console_puthex(info.root_vendor, 4);
  console_putc('\n');
  console_puts("  Device ID   : 0x");
  console_puthex(info.root_device, 4);
  console_putc('\n');
  console_puts("  Secondary   : ");
  console_putu32(info.secondary_bus);
  console_putc('\n');
  console_puts("  Subordinate : ");
  console_putu32(info.subordinate_bus);
  console_putc('\n');
  if (info.secondary_bus == 0 ||
      info.subordinate_bus < info.secondary_bus) {
    console_puts(
        "\nDownstream bus is not configured.\n");
    return;
  }

  if (!info.endpoint_present) {
    console_puts("\nNo downstream device found.\n");
    return;
  }

  console_puts("\nDownstream device:\n");
  console_puts("  Vendor ID   : 0x");
  console_puthex(info.endpoint_vendor, 4);
  console_putc('\n');
  console_puts("  Device ID   : 0x");
  console_puthex(info.endpoint_device, 4);
  console_putc('\n');
  console_puts("  Class       : 0x");
  console_puthex(info.endpoint_class, 6);
  console_putc('\n');
  console_puts("  BAR0        : 0x");
  console_puthex(info.endpoint_bar0, 8);
  console_putc('\n');
  console_puts("  BAR1        : 0x");
  console_puthex(info.endpoint_bar1, 8);
  console_putc('\n');
  if (info.endpoint_vendor == 0x1106U &&
      info.endpoint_device == 0x3483U) {
    console_puts("\nVIA VL805 USB controller detected.\n");
  } else {
    console_puts("Unknown USB device detected.\n");
  }
}

