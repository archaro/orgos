#include "development_config.h"
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "timer.h"
#include "cache.h"
#include "xhci.h"
#include "xhci_transfer.h"
#include "xhci_hw.h"
#include "xhci_driver.h"
#include "xhci_device_internal.h"
#include "xhci_endpoint_internal.h"
#include "xhci_dma_diag.h"
#include "string.h"


static bool xhci_bulk_in_publish(xhci_device_t *device,
    unsigned int index, size_t line);
static bool xhci_bulk_in_advance(xhci_device_t *device, size_t line);
static bool xhci_bulk_in_completion_valid(const xhci_event_t *event,
    uint64_t transfer_trb, uint32_t requested);
static xhci_bulk_in_arm_result_t xhci_bulk_in_stream_start_device(
    xhci_device_t *device);
static void xhci_bulk_in_stream_service_device(xhci_device_t *device);
static bool xhci_bulk_in_stream_get_stats_device( xhci_device_t *device,
    xhci_bulk_in_stream_stats_t *result);
static bool xhci_bulk_in_stream_read_device(xhci_device_t *device,
    xhci_bulk_in_info_t *result);
static xhci_bulk_in_retire_result_t xhci_bulk_in_stream_retire_device(
    xhci_device_t *device);

static bool xhci_bulk_in_publish(xhci_device_t *device,
    unsigned int index, size_t line) {

  xhci_trb_t *ring = device->bulk_in.ring.virtual;
  uintptr_t address = (uintptr_t)&ring[index];
  address &= ~(uintptr_t)(line - 1U);

  return cache_clean((const void *)address, line);
}

static bool xhci_bulk_in_advance(xhci_device_t *device, size_t line) {
  xhci_trb_t *ring = device->bulk_in.ring.virtual;

  // Once the first transfer in a new cycle completes,
  // the controller has traversed the old Link TRB.
  if (device->bulk_in.wrap_pending) {
    xhci_trb_t *link = &ring[XHCI_RING_TRBS - 1U];
    link->control = (link->control & ~XHCI_TRB_CYCLE) |
        (device->bulk_in.cycle ? XHCI_TRB_CYCLE : 0U);
    if (!xhci_bulk_in_publish(device, XHCI_RING_TRBS - 1U, line))
      return false;
    device->bulk_in.wrap_pending = false;
  }

  device->bulk_in.index++;
  // Entry 255 is the Link TRB, not a data TRB.
  if (device->bulk_in.index == XHCI_RING_TRBS - 1U) {
    device->bulk_in.index = 0U;
    device->bulk_in.cycle ^= 1U;
    device->bulk_in.wrap_pending = true;
  }

  return true;
}

xhci_bulk_in_arm_result_t xhci_bulk_in_arm_one(
    xhci_device_t *device) {
  const xhci_controller_status_t *health = xhci_controller_status();
  if (!device)
    return XHCI_BULK_IN_ARM_NOT_READY;

  xhci_bulk_in_receiver_t *receiver = &device->bulk_in.receiver;
  if (receiver->state != XHCI_BULK_IN_IDLE &&
      receiver->state != XHCI_BULK_IN_COMPLETE)
    return XHCI_BULK_IN_ARM_ALREADY_STARTED;

  if (device->lifecycle.quiesced || !device->bulk_in.ready || !device->addressed ||
      !health->running || !health->verified ||
      health->command_ring_failed || health->dispatch_fault != XHCI_DISPATCH_NONE ||
      device->bulk_in.ring.owner != DMA_OWNER_DEVICE)
    return XHCI_BULK_IN_ARM_NOT_READY;

  xhci_info_t controller;
  xhci_port_t port;
  if (!xhci_probe(&controller) || !xhci_port_read(device->root_port, &port) ||
      !port.connected || !port.enabled || !port.powered ||
      port.overcurrent || port.resetting || port.speed != 3U)
    return XHCI_BULK_IN_ARM_NOT_READY;

  cache_info_t cache;
  if (!xhci_cache_get_page_geometry(&cache))
    return XHCI_BULK_IN_ARM_NOT_READY;

  dma_buffer_t *buffer = &device->bulk_in.buffer;
  if (!buffer->pages && !dma_alloc(XHCI_BULK_IN_MAX_DATA, 64U, buffer))
    return XHCI_BULK_IN_ARM_ALLOCATION_FAILED;

  // The device will write into this buffer.
  if (!dma_begin_device(buffer, DMA_FROM_DEVICE))
    return XHCI_BULK_IN_ARM_DMA_FAILED;

  // One outstanding receive TD, submitted at
  // the current Bulk IN producer position.
  unsigned int index = device->bulk_in.index;
  uint32_t cycle = device->bulk_in.cycle ? XHCI_TRB_CYCLE : 0U;
  xhci_trb_t *ring = device->bulk_in.ring.virtual;
  xhci_trb_t *trb = &ring[index];
  trb->parameter = buffer->bus;
#if ORGOS_DEVELOPMENT
  trb->status = device->diagnostic_generation ?
      device->diagnostic_length : XHCI_BULK_IN_MAX_DATA;
#else
  trb->status = XHCI_BULK_IN_MAX_DATA;
#endif
  trb->control = (1U << XHCI_TRB_TYPE_SHIFT) | XHCI_TRB_IOC | cycle;

  uint64_t trb_address = device->bulk_in.ring.bus +
      (uint64_t)index * sizeof(xhci_trb_t);
  if (!xhci_bulk_in_publish(device, index, cache.data_line_size)) {
    receiver->state = XHCI_BULK_IN_FAILED;
    return XHCI_BULK_IN_ARM_RING_FAILED;
  }

  // A completion may arrive immediately after
  // the doorbell, so register its owner first.
  receiver->waiter = xhci_waiter_register(
      XHCI_TRB_TRANSFER_EVENT, device->slot_id,
      XHCI_BULK_IN_DCI, trb_address);

  if (!receiver->waiter) {
    receiver->state = XHCI_BULK_IN_FAILED;
    return XHCI_BULK_IN_ARM_WAITER_FAILED;
  }

  receiver->info = (xhci_bulk_in_info_t){
    .transfer_trb = trb_address,
    .requested = trb->status,
    .slot_id = device->slot_id,
    .endpoint_id = XHCI_BULK_IN_DCI
  };
  receiver->state = XHCI_BULK_IN_PENDING;

  xhci_barrier();

  // Device doorbell, target 3: EP1 IN.
  xhci_write(controller.doorbell_offset +
      4U * device->slot_id, XHCI_BULK_IN_DCI);

  return XHCI_BULK_IN_ARM_OK;
}

static bool xhci_bulk_in_completion_valid(const xhci_event_t *event,
    uint64_t transfer_trb, uint32_t requested) {
  uint32_t residual = event->status & 0x00ffffffU;
  return requested != 0U && requested <= XHCI_BULK_IN_MAX_DATA &&
      event->parameter == transfer_trb && residual <= requested &&
      ((event->completion_code == XHCI_COMPLETION_SUCCESS && !residual) ||
       event->completion_code == XHCI_COMPLETION_SHORT_PACKET);
}

#if (ORGOS_DEVELOPMENT)
bool xhci_dma_diag_selftest(void) {
  const uint64_t trb = 0x12345678000ULL;
  const struct {
    uint64_t event_trb;
    uint32_t requested;
    uint32_t residual;
    uint8_t code;
    bool valid;
  } cases[] = {
    {trb, 64U, 0U, XHCI_COMPLETION_SUCCESS, true},
    {trb, 4U, 0U, XHCI_COMPLETION_SUCCESS, true},
    {trb, 64U, 60U, XHCI_COMPLETION_SHORT_PACKET, true},
    {trb, 64U, 64U, XHCI_COMPLETION_SHORT_PACKET, true},
    {trb, 4U, 5U, XHCI_COMPLETION_SHORT_PACKET, false},
    {trb, 64U, 1U, XHCI_COMPLETION_SUCCESS, false},
    {trb, 0U, 0U, XHCI_COMPLETION_SUCCESS, false},
    {trb, 65U, 0U, XHCI_COMPLETION_SUCCESS, false},
    {trb & 0xffffffffU, 64U, 0U, XHCI_COMPLETION_SUCCESS, false},
    {trb + 16U, 64U, 0U, XHCI_COMPLETION_SUCCESS, false},
    {trb, 64U, 0U, XHCI_COMPLETION_STOPPED, false}
  };
  for (unsigned int i = 0U; i < sizeof(cases) / sizeof(cases[0]); i++) {
    xhci_event_t event = {
      .parameter = cases[i].event_trb, .status = cases[i].residual,
      .completion_code = cases[i].code
    };
    if (xhci_bulk_in_completion_valid(&event, trb, cases[i].requested) !=
        cases[i].valid)
      return false;
  }
  return true;
}
#endif

xhci_bulk_in_state_t xhci_downstream_bulk_in_status(
    xhci_device_t *device, xhci_bulk_in_info_t *result) {
  const xhci_controller_status_t *health = xhci_controller_status();
  if (!device || !result)
    return XHCI_BULK_IN_FAILED;

  xhci_bulk_in_receiver_t *receiver = &device->bulk_in.receiver;

  if (receiver->state == XHCI_BULK_IN_PENDING) {
    // An event-stream failure makes completion
    // uncertain. Do not inspect device-owned DMA.
    if (health->dispatch_fault != XHCI_DISPATCH_NONE) {
      receiver->state = XHCI_BULK_IN_FAILED;
    } else if (receiver->waiter && receiver->waiter->completed) {
      xhci_event_t event = receiver->waiter->event;
      xhci_waiter_release(receiver->waiter);
      receiver->waiter = NULL;
      receiver->info.completion_code = event.completion_code;
      receiver->info.event_parameter = event.parameter;
      receiver->info.event_status = event.status;

      // For this single-TRB TD, the low 24 bits
      // represent the number of bytes not received.
      uint32_t residual = event.status & 0x00ffffffU;
      receiver->info.residual = residual;
      if (!xhci_bulk_in_completion_valid(&event,
              receiver->info.transfer_trb, receiver->info.requested)) {
        receiver->state = XHCI_BULK_IN_FAILED;
      } else {
        dma_buffer_t *buffer = &device->bulk_in.buffer;
        if (!dma_end_device(buffer)) {
          receiver->state = XHCI_BULK_IN_FAILED;
        } else {
          uint32_t received = receiver->info.requested - residual;
          const uint8_t *bytes = buffer->virtual;
          for (uint32_t i = 0U; i < received; i++)
            receiver->info.data[i] = bytes[i];

          receiver->info.received = received;
          // The completed TD has been consumed.
          // Advance the producer before another arm.
          cache_info_t cache;
          if (!xhci_cache_get_page_geometry(&cache) ||
              !xhci_bulk_in_advance(device, cache.data_line_size)) {
            receiver->state = XHCI_BULK_IN_FAILED;
          } else {
            receiver->state = XHCI_BULK_IN_COMPLETE;
          }
        }
      }
    }
  }

  *result = receiver->info;
  return receiver->state;
}

xhci_in_reconcile_result_t
xhci_bulk_in_quiesced_reconcile_device(xhci_device_t *device) {
  const xhci_controller_status_t *health = xhci_controller_status();
  if (!device)
    return XHCI_IN_RECONCILE_NOT_READY;

  xhci_bulk_in_receiver_t *receiver = &device->bulk_in.receiver;

  if (!receiver->started)
    return XHCI_IN_RECONCILE_NOT_STARTED;

  // Never inspect an active stream or a controller
  // whose event-dispatch state is uncertain.
  if (!device->lifecycle.quiesced || device->lifecycle.slot_disabled ||
      health->dispatch_fault != XHCI_DISPATCH_NONE)
    return XHCI_IN_RECONCILE_NOT_READY;

  if (receiver->state == XHCI_BULK_IN_FAILED ||
      receiver->state == XHCI_BULK_IN_COMPLETE)
    return XHCI_IN_RECONCILE_RESOLVED;

  if (receiver->state != XHCI_BULK_IN_PENDING)
    return XHCI_IN_RECONCILE_FAILED;

  // A registered waiter must remain intact until
  // its completion has been delivered and consumed.
  if (!receiver->waiter)
    return XHCI_IN_RECONCILE_FAILED;

  if (!receiver->waiter->completed)
    return XHCI_IN_RECONCILE_PENDING;

  xhci_bulk_in_info_t info = {0};
  xhci_bulk_in_state_t state = xhci_downstream_bulk_in_status(device, &info);
  if (state != XHCI_BULK_IN_FAILED && state != XHCI_BULK_IN_COMPLETE)
    return XHCI_IN_RECONCILE_FAILED;

  // The stream is no longer operational. Preserve
  // its transfer result for diagnostics, and do
  // not submit another transfer after disconnection.
  receiver->failed = true;

  return XHCI_IN_RECONCILE_OK;
}

static xhci_bulk_in_arm_result_t xhci_bulk_in_stream_start_device(
    xhci_device_t *device) {
  if (!device || xhci_device_diagnostic_owned(device))
    return XHCI_BULK_IN_ARM_NOT_READY;

  xhci_bulk_in_receiver_t *receiver = &device->bulk_in.receiver;

  if (receiver->started)
    return XHCI_BULK_IN_ARM_ALREADY_STARTED;

  xhci_bulk_in_arm_result_t result = xhci_bulk_in_arm_one(device);
  receiver->stats.last_arm_result = result;
  if (result != XHCI_BULK_IN_ARM_OK)
    return result;

  receiver->started = true;
  receiver->queued = false;

  return XHCI_BULK_IN_ARM_OK;
}

static void xhci_bulk_in_stream_service_device(xhci_device_t *device) {
  if (!device || xhci_device_diagnostic_owned(device))
    return;

  xhci_bulk_in_receiver_t *receiver = &device->bulk_in.receiver;

  if (!receiver->started || receiver->failed || device->lifecycle.quiesced)
    return;

  xhci_bulk_in_info_t info;
  xhci_bulk_in_state_t state = xhci_downstream_bulk_in_status(device, &info);
  if (state == XHCI_BULK_IN_FAILED) {
    receiver->failed = true;
    return;
  }

  // Nothing has completed yet.
  if (state == XHCI_BULK_IN_PENDING)
    return;

  if (state != XHCI_BULK_IN_COMPLETE) {
    receiver->failed = true;
    return;
  }

  if (!receiver->queued) {
    // With one outstanding TD and arming disabled
    // at capacity, this must never be reached.
    if (receiver->queue_count == XHCI_BULK_IN_QUEUE_CAPACITY) {
      receiver->failed = true;
      return;
    }

    unsigned int tail = (receiver->queue_head +
        receiver->queue_count) % XHCI_BULK_IN_QUEUE_CAPACITY;
    receiver->queue[tail] = info;
    receiver->queue_count++;
    receiver->queued = true;
    receiver->stats.transfers++;
    receiver->stats.bytes += info.received;
    receiver->stats.last_completion_code = info.completion_code;

    if (receiver->queue_count > receiver->stats.queue_peak)
      receiver->stats.queue_peak = receiver->queue_count;

    // Count transitions past the final data TRB.
    uint64_t last_trb = device->bulk_in.ring.bus +
        (uint64_t)(XHCI_RING_TRBS - 2U) * sizeof(xhci_trb_t);
    if (info.transfer_trb == last_trb)
      receiver->stats.ring_wraps++;
    if (receiver->queue_count == XHCI_BULK_IN_QUEUE_CAPACITY)
      receiver->stats.pauses++;
  }

  // Do not submit another transfer until there is
  // space to retain its eventual completion.
  if (receiver->queue_count == XHCI_BULK_IN_QUEUE_CAPACITY)
    return;

  xhci_bulk_in_arm_result_t result = xhci_bulk_in_arm_one(device);
  receiver->stats.last_arm_result = result;
  if (result != XHCI_BULK_IN_ARM_OK) {
    receiver->failed = true;
    return;
  }

  receiver->queued = false;
}

static bool xhci_bulk_in_stream_get_stats_device( xhci_device_t *device,
    xhci_bulk_in_stream_stats_t *result) {
  if (!device || !result)
    return false;

  xhci_bulk_in_receiver_t *receiver = &device->bulk_in.receiver;

  *result = (xhci_bulk_in_stream_stats_t){
    .started = receiver->started,
    .failed = receiver->failed,
    .paused = receiver->started && !receiver->failed && receiver->queued &&
        receiver->queue_count == XHCI_BULK_IN_QUEUE_CAPACITY,
    .queue_depth = receiver->queue_count,
    .queue_peak = receiver->stats.queue_peak,
    .pauses = receiver->stats.pauses,
    .ring_wraps = receiver->stats.ring_wraps,
    .transfers = receiver->stats.transfers,
    .bytes = receiver->stats.bytes,
    .last_completion_code = receiver->stats.last_completion_code,
    .last_arm_result = receiver->stats.last_arm_result
  };

  return true;
}

static bool xhci_bulk_in_stream_read_device(xhci_device_t *device,
    xhci_bulk_in_info_t *result) {
  if (!device || !result || xhci_device_diagnostic_owned(device))
    return false;

  xhci_bulk_in_receiver_t *receiver = &device->bulk_in.receiver;

  if (receiver->queue_count == 0U)
    return false;

  *result = receiver->queue[receiver->queue_head];
  receiver->queue_head = (receiver->queue_head + 1U) %
      XHCI_BULK_IN_QUEUE_CAPACITY;

  receiver->queue_count--;
  return true;
}

static xhci_bulk_in_retire_result_t xhci_bulk_in_stream_retire_device(
    xhci_device_t *device) {
  const xhci_controller_status_t *health = xhci_controller_status();
  if (!device)
    return XHCI_BULK_IN_RETIRE_NOT_READY;

  xhci_bulk_in_receiver_t *receiver = &device->bulk_in.receiver;

  if (!receiver->started)
    return XHCI_BULK_IN_RETIRE_NOT_STARTED;

  // The controller must have relinquished
  // the slot before retiring receiver state.
  if (!device->lifecycle.quiesced || !device->lifecycle.slot_disabled ||
      device->lifecycle.cleaned || !health->running ||
      !health->verified || health->command_outstanding ||
      health->command_ring_failed || health->dispatch_fault != XHCI_DISPATCH_NONE)
    return XHCI_BULK_IN_RETIRE_NOT_READY;

  // The event dispatcher must no longer have
  // any outstanding owner for this device.
  if (receiver->waiter || receiver->state == XHCI_BULK_IN_PENDING ||
      device->ep0.active || device->bulk_out.active)
    return XHCI_BULK_IN_RETIRE_BUSY;

  for (unsigned int i = 0U; i < XHCI_EVENT_WAITERS; i++) {
    const xhci_event_waiter_t *waiter = xhci_completion_at(i);
    if (waiter->active && waiter->slot_id == device->slot_id)
      return XHCI_BULK_IN_RETIRE_BUSY;
  }

  // The receiver must have reached a terminal
  // transfer state before we discard its state.
  if (receiver->state != XHCI_BULK_IN_FAILED &&
      receiver->state != XHCI_BULK_IN_COMPLETE)
    return XHCI_BULK_IN_RETIRE_BUSY;

  // Disable Slot has completed. The controller
  // no longer owns this endpoint's execution.
  receiver->started = false;
  receiver->failed = false;
  receiver->queued = false;
  receiver->state = XHCI_BULK_IN_IDLE;
  receiver->waiter = NULL;
  receiver->queue_head = 0U;
  receiver->queue_count = 0U;

  // Preserve the last transfer information and
  // statistics until downstream recycling.
  return XHCI_BULK_IN_RETIRE_OK;
}

// Public Bulk IN operations resolve downstream
// device contexts by hardware slot ID.
//
// The stream service visits every assigned
// downstream context independently.
xhci_in_reconcile_result_t xhci_bulk_in_quiesced_reconcile( uint8_t slot_id) {
  xhci_device_t *device = xhci_downstream_by_slot(slot_id);
  return xhci_bulk_in_quiesced_reconcile_device(device);
}

xhci_bulk_in_arm_result_t xhci_bulk_in_stream_start(uint8_t slot_id) {
  xhci_device_t *device = xhci_downstream_by_slot(slot_id);
  return xhci_bulk_in_stream_start_device(device);
}

void xhci_bulk_in_stream_service(void) {
  for (unsigned int i = 1U; i < XHCI_MAX_DEVICES; i++) {
    xhci_device_t *device = xhci_device_at(i);

    // Do not service an unassigned or ambiguously
    // owned hardware slot.
    if (device->slot_id == 0U ||
        xhci_downstream_by_slot(device->slot_id) != device)
      continue;

    xhci_bulk_in_stream_service_device(device);
  }
}

bool xhci_bulk_in_stream_get_stats(uint8_t slot_id,
    xhci_bulk_in_stream_stats_t *result) {

  xhci_device_t *device = xhci_downstream_by_slot(slot_id);
  return xhci_bulk_in_stream_get_stats_device(device, result);
}

bool xhci_bulk_in_stream_read(uint8_t slot_id, xhci_bulk_in_info_t *result) {
  xhci_device_t *device = xhci_downstream_by_slot(slot_id);
  return xhci_bulk_in_stream_read_device(device, result);
}

xhci_bulk_in_retire_result_t xhci_bulk_in_stream_retire( uint8_t slot_id) {
  xhci_device_t *device = xhci_downstream_by_slot(slot_id);
  return xhci_bulk_in_stream_retire_device(device);
}

unsigned int xhci_bulk_in_service_completed(void) {
  unsigned int serviced = 0;
  for (unsigned int i = 0; i < XHCI_MAX_DEVICES; i++) {
    xhci_device_t *device = xhci_device_at(i);
    xhci_bulk_in_receiver_t *receiver = &device->bulk_in.receiver;
    if (device->slot_id == 0U || device->lifecycle.quiesced ||
        !receiver->started || receiver->failed ||
        !receiver->waiter || !receiver->waiter->completed ||
        receiver->waiter->slot_id != device->slot_id)
      continue;
    xhci_bulk_in_stream_service_device(device);
    serviced++;
  }
  return serviced;
}

