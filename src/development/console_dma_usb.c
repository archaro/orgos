#include "development_procedures.h"
#include "console_output.h"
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

void development_dma_status(void) {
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


