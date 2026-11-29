#include "console.h"
#include "console_args.h"
#include "console_commands.h"
#include "usb_dma_diag.h"
#include "xhci_dma_diag.h"

static const char *dma_diag_state_name(xhci_dma_diag_state_t state) {
  switch (state) {
    case XHCI_DMA_DIAG_ALLOCATED: return "ALLOCATED";
    case XHCI_DMA_DIAG_PENDING: return "PENDING";
    case XHCI_DMA_DIAG_COMPLETE: return "COMPLETE";
    case XHCI_DMA_DIAG_FAILED: return "FAILED";
    case XHCI_DMA_DIAG_CANCELLED: return "CANCELLED";
    case XHCI_DMA_DIAG_UNCERTAIN: return "UNCERTAIN";
  }
  return "INVALID";
}

static void dma_diag_address(const char *label, uint64_t value) {
  console_puts(label);
  console_puthex64(value);
  console_puts("\n");
}

static void dma_diag_status(void) {
  xhci_dma_diag_info_t info = {0};
  if (!xhci_dma_diag_get(&info)) {
    console_puts("No DMA USB diagnostic session.\n");
    return;
  }
  console_printf("DMA USB generation=%u slot=%u %s state=%s\n",
      info.generation, (unsigned int)info.slot_id,
      info.input ? "IN" : "OUT", dma_diag_state_name(info.state));
  console_printf("  Allocated: yes; submitted: %s; submit result: %u\n",
      info.submitted ? "yes" : "no", info.submit_result);
  dma_diag_address("  Requested PA : ", info.requested_pa);
  dma_diag_address("  Actual PA    : ", info.physical);
  dma_diag_address("  CPU VA       : ", info.virtual_address);
  dma_diag_address("  DMA bus      : ", info.bus);
  dma_diag_address("  TRB buffer   : ", info.programmed_bus);
  dma_diag_address("  Transfer TRB : ", info.transfer_trb);
  dma_diag_address("  Event TRB    : ", info.event_trb);
  console_puts("  Allocated extent: ");
  console_putu64(info.extent);
  console_printf("; requested=%u received=%u residual=%u\n",
      info.requested, info.received, info.residual);
  console_printf("  Completion code=%u event status=",
      (unsigned int)info.completion_code);
  console_puthex(info.event_status, 8U);
  console_printf(" timeout=%s\n", info.timed_out ? "yes" : "no");
  console_printf("  Ownership: %s; resources: %s\n",
      info.reclaimed ? "released" : (info.cpu_owned ? "CPU" : "device"),
      info.reclaimed ? "RECLAIMED" :
      (!info.cpu_owned && info.state != XHCI_DMA_DIAG_PENDING ?
       "QUARANTINED" : "RETAINED"));
  if (info.submitted) {
    console_printf("  Selected allocation / submitted TRB: %s\n",
        info.requested_pa == info.physical && info.bus == info.programmed_bus ?
        "MATCH" : "MISMATCH");
  }
  if (info.sentinel_checked) {
    console_printf("  Sentinel outside received extent: %u mismatches\n",
        info.sentinel_mismatches);
    console_puts("  Received USB-MIDI bytes (CPU-owned snapshot):");
    for (uint32_t i = 0U; i < info.received; i++) {
      console_puts(" ");
      console_puthex(info.data[i], 2U);
    }
    console_puts("\n");
  }
}

void cmd_dma_usb(const char *args) {
  if (console_arg_command(&args, "test")) {
    console_printf("Synthetic DMA USB completion checks: %s\n",
        xhci_dma_diag_selftest() ? "PASS" : "FAILED");
    return;
  }
  if (console_arg_command(&args, "status")) {
    dma_diag_status();
    return;
  }
  if (console_arg_word(&args, "retire")) {
    uint32_t generation;
    if (!console_arg_generation(args, &generation))
      goto usage;
    console_puts(usb_dma_diag_retire(generation) ?
        "Retirement armed; inspect status and USB lifecycle.\n" :
        "Retirement rejected; retain resources and inspect lifecycle.\n");
    return;
  }

  bool input = console_arg_word(&args, "in");
  if (!input && !console_arg_word(&args, "out"))
    goto usage;
  unsigned int generation;
  uint64_t physical;
  uint8_t data[64];
  unsigned int length = 0U;
  if (!console_arg_uint(&args, &generation) || !generation ||
      !console_arg_hex64(&args, &physical))
    goto usage;
  if (input) {
    if (!console_arg_uint(&args, &length) || !console_arg_end(args))
      goto usage;
  } else {
    while (!console_arg_end(args)) {
      uint64_t byte;
      if (length == sizeof(data) ||
          !console_arg_hex64(&args, &byte) || byte > 255U)
        goto usage;
      data[length++] = (uint8_t)byte;
    }
  }
  if (!length || length > 64U)
    goto usage;
  dma_diag_address("Requested CPU PA: ", physical);
  if (!usb_dma_diag_start(generation, physical, input, data, length)) {
    console_puts("Rejected: device/service ownership, controller state, or "
        "exact allocation unavailable. No substitute allocation.\n");
    return;
  }
  dma_diag_status();
  return;

usage:
  console_puts("Usage: dma usb in <generation> <hex-PA> <1..64>\n"
      "       dma usb out <generation> <hex-PA> <hex-byte>... (1..64)\n"
      "       dma usb status\n"
      "       dma usb test\n"
      "       dma usb retire <generation>\n");
}
