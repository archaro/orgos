#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "page.h"

// Privileged foreground diagnostics only; never an application MIDI API.
// The USB caller validates generation and service ownership before start.
typedef enum {
  XHCI_DMA_DIAG_ALLOCATED,
  XHCI_DMA_DIAG_PENDING,
  XHCI_DMA_DIAG_COMPLETE,
  XHCI_DMA_DIAG_FAILED,
  XHCI_DMA_DIAG_CANCELLED,
  XHCI_DMA_DIAG_UNCERTAIN
} xhci_dma_diag_state_t;

typedef struct {
  uint32_t generation;
  uint8_t slot_id;
  bool input;
  bool submitted;
  bool timed_out;
  bool reclaimed;
  bool cpu_owned;
  bool sentinel_checked;
  uint32_t sentinel_mismatches;
  xhci_dma_diag_state_t state;
  uint32_t submit_result;
  uint32_t requested;
  uint32_t received;
  uint32_t residual;
  uint8_t completion_code;
  uint64_t requested_pa;
  uint64_t physical;
  uint64_t virtual_address;
  uint64_t bus;
  uint64_t extent;
  uint64_t programmed_bus;
  uint64_t transfer_trb;
  uint64_t event_trb;
  uint32_t event_status;
  uint8_t data[64];
} xhci_dma_diag_info_t;

bool xhci_dma_diag_selftest(void);
bool xhci_dma_diag_owned(uint8_t slot_id);
bool xhci_dma_diag_start(uint8_t slot_id, uint32_t generation,
    paddr_t physical, bool input, const uint8_t *data, uint32_t length);
void xhci_dma_diag_service(void);
bool xhci_dma_diag_get(xhci_dma_diag_info_t *info);
