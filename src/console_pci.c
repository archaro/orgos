#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#include "console.h"
#include "application.identity.h"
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


void cmd_pci(const char *args) {
  const char *dma_args = args;
  if (console_arg_word(&dma_args, "dma") &&
      console_arg_command(&dma_args, "test")) {
    cmd_pci_dma_test();
    return;
  }
  if (console_arg_word(&args, "msi")) {
    if (console_arg_word(&args, "mode")) {
#if !EMBEDDED_APPLICATION_IS_CONSOLE
      if (console_arg_command(&args, "on")) {
        console_puts(usb_msi_mode_set(true) ? "Continuous MSI enabled.\n" :
            "Unable to enable continuous MSI.\n");
        return;
      }
      if (console_arg_command(&args, "off")) {
        usb_msi_mode_info_t before = {0}, after = {0};
        usb_msi_mode_get_info(&before);
        bool accepted = usb_msi_mode_set(false);
        if (!usb_msi_mode_get_info(&after) || !accepted || after.disarm_failed)
          console_puts("MSI disable unverified; retain failure evidence.\n");
        else
          console_puts(before.enabled ? "Continuous MSI disarming verified.\n" :
              "Continuous MSI already disabled; no new verification.\n");
        return;
      }
#else
      console_puts("MSI configuration: use EL0 pci msi mode on|off.\n");
#endif
    } else {
      const char *probe = args;
      bool software = console_arg_command(&probe, "test");
      probe = args;
      bool repeated = console_arg_command(&probe, "repeat-test");
      if (software || repeated) {
        usb_msi_mode_info_t mode = {0};
        if (!usb_msi_mode_get_info(&mode) || mode.enabled) {
          console_puts("Require available, disabled continuous MSI mode.\n");
          return;
        }
        if (software) cmd_pci_msi_test();
        else cmd_pci_msi_repeat_test();
        return;
      }
    }
  }
  console_puts("Usage: pci dma test | msi mode on|off | msi test|repeat-test\n"
      "PCIe observations: EL0 pci.\n");
}
