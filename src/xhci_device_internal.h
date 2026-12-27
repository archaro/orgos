#pragma once

// Driver-private device records. The device owner admits/recycles records;
// each endpoint implementation owns the state grouped beneath its name.
#include <stddef.h>
#include "dma.h"
#include "xhci_completion.h"
#include "xhci_transfer.h"
#include "usb_topology.h"
#include "development_config.h"

#define XHCI_MAX_DEVICES (USB_HUB_PORTS + 1U)

typedef struct {
  // Operations which must not be retried after
  // an uncertain controller completion.
  bool slot_requested;
  bool address_attempted;
  bool ep0_update_attempted;
  bool bulk_attempted;
  bool disable_attempted;
  bool stop_out_attempted;
  bool stop_in_attempted;
  // State established by controlled teardown.
  bool quiesced;
  bool slot_disabled;
  bool cleaned;
} xhci_device_lifecycle_t;

typedef struct {
  uint32_t queue_peak, pauses, ring_wraps;
  uint64_t transfers, bytes;
  uint8_t last_completion_code;
  xhci_bulk_in_arm_result_t last_arm_result;
} xhci_bulk_in_counters_t;

typedef struct {
  // Current receive transfer.
  xhci_bulk_in_state_t state;
  xhci_bulk_in_info_t info;
  xhci_event_waiter_t *waiter;
  // Completed transfers awaiting consumption.
  xhci_bulk_in_info_t queue[XHCI_BULK_IN_QUEUE_CAPACITY];
  unsigned int queue_head;
  unsigned int queue_count;
  // Continuous receiver state.
  bool started;
  bool failed;
  bool queued;
  // Statistics belong to this receiver's lifetime.
  xhci_bulk_in_counters_t stats;
} xhci_bulk_in_receiver_t;

typedef struct {
  dma_buffer_t ring, buffer;
  uint16_t max_packet;
  unsigned int index, cycle;
  bool wrap_pending, failed, active;
  xhci_ep0_completion_t completion;
  xhci_control_ref_t operation;
  xhci_control_async_info_t async;
  uint64_t started_us;
  uint16_t requested;
  uint8_t operational;
} xhci_ep0_t;
typedef struct {
  dma_buffer_t ring, buffer;
  unsigned int index, cycle;
  bool ready, active, failed, wrap_pending;
  xhci_event_waiter_t *waiter;
  xhci_bulk_out_async_info_t async;
  uint64_t started_us;
  xhci_stop_event_state_t stop;
} xhci_bulk_out_t;
typedef struct {
  dma_buffer_t ring, buffer;
  unsigned int index, cycle;
  bool ready, wrap_pending;
  xhci_bulk_in_receiver_t receiver;
  xhci_stop_event_state_t stop;
} xhci_bulk_in_t;
typedef struct {
  dma_buffer_t ring, buffer;
  uint8_t dci;
  uint16_t mps;
  bool ready;
  unsigned int index, cycle;
  bool wrap_pending;
} xhci_interrupt_t;
typedef struct {
  dma_buffer_t input, output;
  uint8_t slot_id, root_port, hub_slot, hub_port, speed, context_size;
  uint32_t route_string;
  bool prepared, addressed;
  xhci_device_lifecycle_t lifecycle;
  xhci_ep0_t ep0;
  xhci_bulk_in_t bulk_in;
  xhci_bulk_out_t bulk_out;
  xhci_interrupt_t interrupt;
#if ORGOS_DEVELOPMENT
  uint32_t diagnostic_generation, diagnostic_length;
#endif
} xhci_device_t;

bool xhci_device_diagnostic_owned(const xhci_device_t *device);
xhci_device_t *xhci_device_by_slot(uint8_t slot_id);
xhci_device_t *xhci_downstream_by_slot(uint8_t slot_id);
xhci_event_waiter_t *xhci_waiter_register(uint8_t type,
    uint8_t slot_id, uint8_t endpoint_id, uint64_t trb_address);
xhci_route_target_t xhci_completion_target(xhci_device_t *device);
bool xhci_bulk_ring_init(dma_buffer_t *buffer);
xhci_device_t *xhci_device_at(unsigned int index);
xhci_device_t *xhci_internal_hub(void);
bool xhci_internal_hub_configured(void);
