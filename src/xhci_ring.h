#pragma once

#include "cache.h"
#include "dma.h"
#include "xhci.h"
#include "xhci_hw.h"

// Single-TRB transfer producers only. The endpoint owner establishes DMA
// ownership and definitive completion before calling these mechanics.
static inline bool xhci_ring_publish(const dma_buffer_t *buffer,
    unsigned int index, size_t line) {
  xhci_trb_t *ring=buffer->virtual;
  uintptr_t address=(uintptr_t)&ring[index] & ~(uintptr_t)(line-1U);
  return cache_clean((const void *)address,line);
}

static inline bool xhci_ring_complete(const dma_buffer_t *buffer,
    unsigned int *index, unsigned int *cycle, bool *wrap_pending, size_t line) {
  xhci_trb_t *ring=buffer->virtual;
  // The first completion in the new cycle proves that the controller has
  // traversed the old Link TRB. Never publish its new cycle before that.
  if (*wrap_pending) {
    xhci_trb_t *link=&ring[XHCI_RING_TRBS-1U];
    link->control=(link->control & ~XHCI_TRB_CYCLE) |
        (*cycle ? XHCI_TRB_CYCLE : 0U);
    if (!xhci_ring_publish(buffer,XHCI_RING_TRBS-1U,line)) return false;
    *wrap_pending=false;
  }
  if (++*index==XHCI_RING_TRBS-1U) {
    *index=0;
    *cycle^=1U;
    *wrap_pending=true;
  }
  return true;
}
