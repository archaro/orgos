#pragma once

// Internal controller services. Health is a live read-only view; only the
// controller owner writes it. Endpoint owners do not acquire controller DMA.
#include "cache.h"
#include "xhci_device_internal.h"

typedef enum {
  XHCI_DISPATCH_NONE,
  XHCI_DISPATCH_OK,
  XHCI_DISPATCH_READ_ERROR,
  XHCI_DISPATCH_UNHANDLED
} xhci_dispatch_result_t;

typedef struct {
  bool running, verified, command_outstanding, command_ring_failed;
  xhci_dispatch_result_t dispatch_fault;
} xhci_controller_status_t;

uint32_t xhci_read(uint32_t offset);
void xhci_write(uint32_t offset, uint32_t value);
// Fetch once per operation, as before; callers retain their own failure status
// and ordering relative to DMA handoff, publication and completion ownership.
bool xhci_cache_get_page_geometry(cache_info_t *cache);
xhci_dispatch_result_t xhci_dispatch_wait_step(void);
uint32_t xhci_controller_dma_pages(void);
const xhci_controller_status_t *xhci_controller_status(void);
const dma_buffer_t *xhci_controller_dcbaa(void);
void xhci_barrier(void);
