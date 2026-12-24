// Run the actual endpoint/device fault procedures against synthetic records.
#include <assert.h>
#include <stdio.h>
#include "xhci.h"
#include "xhci_transfer.h"
#include "xhci_dma_diag.h"
int main(void) {
  assert(xhci_dma_diag_selftest());
  assert(xhci_ep0_match_selftest());
  assert(xhci_ep0_late_selftest());
  assert(xhci_ep0_recovery_selftest());
  assert(xhci_bulk_out_stop_selftest());
  assert(xhci_cancellation_fault_selftest());
  assert(xhci_route_fault_selftest());
  assert(xhci_disable_fault_selftest());
  puts("xHCI owners: PASS (actual completion/EP0/OUT/stop/cancellation/route/disable procedures)");
  puts("Synthetic records only; no MMIO, cache, DMA or hardware execution.");
}
