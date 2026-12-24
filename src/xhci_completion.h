#pragma once

// Internal completion ownership. No MMIO, cache maintenance, DMA transitions
// or device-table lookup occurs here. The driver validates unique slot
// ownership before registration and supplies exact current routing views.
#include <stdbool.h>
#include <stdint.h>
#include "xhci.h"

#define XHCI_BULK_IN_DCI 3U
#define XHCI_BULK_OUT_DCI 4U
#define XHCI_EVENT_WAITERS 8U
#define XHCI_COMMAND_WAITER_RESERVE 1U
#define XHCI_TRB_TRANSFER_EVENT 32U
#define XHCI_TRB_COMMAND_EVENT 33U

typedef struct {
  uint64_t parameter;
  uint32_t status;
  uint32_t control;
  uint8_t type;
  uint8_t completion_code;
  uint8_t slot_id;
  uint8_t port_id;
} xhci_event_t;

typedef struct xhci_event_waiter xhci_event_waiter_t;

typedef struct {
  bool submitted;
  bool completion_seen;
  uint8_t completion_code;
  // The synchronous operation has returned,
  // but the hardware outcome remains unknown.
  bool uncertain;
  // Retained until a definitive completion or
  // a future, verified cancellation procedure.
  xhci_event_waiter_t *waiter;
  uint32_t late_completions;
} xhci_ep0_completion_t;

struct xhci_event_waiter {
  bool active;
  bool completed;
  uint8_t type;
  uint8_t slot_id;
  uint8_t endpoint_id;
  uint64_t trb_address;
  uint64_t td_start;
  xhci_event_t event;
};
typedef struct {
  bool armed;
  bool received;
  uint8_t slot_id;
  uint8_t endpoint_id;
  uint8_t completion_code;
  uint64_t trb_address;
} xhci_stop_event_state_t;

typedef struct {
  uint64_t bus;
  unsigned int pages;
} xhci_completion_ring_t;
typedef struct {
  uint8_t slot_id;
  xhci_ep0_completion_t *ep0;
  xhci_stop_event_state_t *stop_in, *stop_out;
  xhci_completion_ring_t in_ring, out_ring;
} xhci_route_target_t;
typedef enum {
  XHCI_ROUTE_MATCHED,
  XHCI_ROUTE_STOPPED,
  XHCI_ROUTE_DUPLICATE,
  XHCI_ROUTE_UNMATCHED,
  XHCI_ROUTE_INVALID
} xhci_route_result_t;

typedef struct {
  unsigned int high_water;
  uint32_t capacity_rejections, duplicate_rejections, invalid_rejections;
} xhci_completion_stats_t;

xhci_event_waiter_t *xhci_completion_register(uint8_t type, uint8_t slot,
    uint8_t endpoint, uint64_t trb_address);
void xhci_completion_invalid_registration(void);
void xhci_waiter_release(xhci_event_waiter_t *waiter);
// Read-only inventory; live owners retain their stable registration pointer.
const xhci_event_waiter_t *xhci_completion_at(unsigned int index);
void xhci_completion_get_stats(xhci_completion_stats_t *stats);
bool xhci_completion_slot_busy(uint8_t slot);
bool xhci_completion_waiters_busy(const xhci_event_waiter_t *waiters,
    unsigned int count, uint8_t slot);
bool xhci_stopped_code(uint8_t code);
bool xhci_ep0_late_reconcile(xhci_ep0_completion_t *owner,
    xhci_event_waiter_t *waiter);
xhci_route_result_t xhci_completion_route(const xhci_event_t *event,
    const xhci_route_target_t *target, xhci_event_waiter_t *waiters,
    unsigned int count);
xhci_route_result_t xhci_completion_deliver(const xhci_event_t *event,
    const xhci_route_target_t *target);

bool xhci_waiter_matches(const xhci_event_waiter_t *waiter,
    const xhci_event_t *event, uint8_t endpoint_id);

bool xhci_stop_event_record(xhci_stop_event_state_t *stop,
    const xhci_event_t *event, uint8_t endpoint_id);
