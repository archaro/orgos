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

#if ORGOS_DEVELOPMENT
static xhci_dma_diag_info_t dma_diagnostic;
static uint64_t dma_diagnostic_started;
#define XHCI_DMA_DIAG_IN_TIMEOUT_US 10000000ULL


#if (ORGOS_DEVELOPMENT)
bool xhci_dma_diag_start(uint8_t slot_id, uint32_t generation,
    paddr_t physical, bool input, const uint8_t *data, uint32_t length) {
  const xhci_controller_status_t *health = xhci_controller_status();
  xhci_device_t *device = xhci_downstream_by_slot(slot_id);
  if (!device || !generation || !length || length > 64U ||
      (!input && !data) ||
      (dma_diagnostic.generation && !dma_diagnostic.reclaimed) ||
      device->diagnostic_generation || device->lifecycle.quiesced ||
      !device->addressed || !device->bulk_in.ready ||
      !device->bulk_out.ready || device->ep0.active || device->ep0.failed ||
      device->bulk_out.active || device->bulk_out.failed ||
      device->bulk_out.async.state != XHCI_BULK_OUT_ASYNC_IDLE ||
      device->bulk_in.receiver.started || device->bulk_in.receiver.waiter ||
      device->bulk_in.receiver.queue_count ||
      device->bulk_in.receiver.state != XHCI_BULK_IN_IDLE ||
      !health->running || !health->verified || health->command_outstanding ||
      health->command_ring_failed || health->dispatch_fault != XHCI_DISPATCH_NONE)
    return false;

  for (unsigned int i = 0U; i < XHCI_EVENT_WAITERS; i++) {
    const xhci_event_waiter_t *waiter = xhci_completion_at(i);
    if (waiter->active && waiter->slot_id == slot_id)
      return false;
  }

  dma_buffer_t *buffer = input ?
      &device->bulk_in.buffer : &device->bulk_out.buffer;
  if (buffer->pages && buffer->owner != DMA_OWNER_CPU)
    return false;

  // Enumeration may have sent the startup EOX through the ordinary OUT
  // buffer. It is CPU-owned and has no waiter or service owner here.
  if (buffer->pages && !dma_free(buffer))
    return false;
  if (!dma_alloc_at(physical, length, PAGE_SIZE, buffer))
    return false;
  device->diagnostic_generation = generation;
  device->diagnostic_length = length;
  dma_diagnostic = (xhci_dma_diag_info_t){
    .generation = generation, .slot_id = slot_id, .input = input,
    .state = XHCI_DMA_DIAG_ALLOCATED, .requested = length,
    .requested_pa = physical, .physical = buffer->physical,
    .virtual_address = (uintptr_t)buffer->virtual, .bus = buffer->bus,
    .extent = (uint64_t)buffer->pages * PAGE_SIZE, .cpu_owned = true
  };

  uint8_t *bytes = buffer->virtual;
  for (uint64_t i = 0U; i < dma_diagnostic.extent; i++)
    bytes[i] = (uint8_t)(0xa5U ^ i ^ (i >> 8));
  if (!input) {
    for (uint32_t i = 0U; i < length; i++)
      bytes[i] = data[i];
  }

  dma_diagnostic_started = timer_now_us();
  if (input) {
    xhci_bulk_in_arm_result_t result = xhci_bulk_in_arm_one(device);
    dma_diagnostic.submit_result = result;
    dma_diagnostic.submitted = result == XHCI_BULK_IN_ARM_OK;
    // Even failed publication retains this allocation for slot cleanup.
    device->bulk_in.receiver.started = true;
    if (!dma_diagnostic.submitted) {
      device->bulk_in.receiver.state = XHCI_BULK_IN_FAILED;
      device->bulk_in.receiver.failed = true;
    }
    dma_diagnostic.transfer_trb = device->bulk_in.receiver.info.transfer_trb;
    if (dma_diagnostic.submitted) {
      xhci_trb_t *ring = device->bulk_in.ring.virtual;
      dma_diagnostic.programmed_bus =
          ring[device->bulk_in.index].parameter;
    }
  } else {
    xhci_bulk_out_result_t result =
        xhci_bulk_out_start(slot_id, data, length, true);
    dma_diagnostic.submit_result = result;
    dma_diagnostic.submitted = result == XHCI_BULK_OUT_OK;
    dma_diagnostic.transfer_trb =
        device->bulk_out.async.transfer.transfer_trb;
    if (dma_diagnostic.submitted) {
      xhci_trb_t *ring = device->bulk_out.ring.virtual;
      dma_diagnostic.programmed_bus =
          ring[device->bulk_out.index].parameter;
    }
  }
  dma_diagnostic.cpu_owned = buffer->owner == DMA_OWNER_CPU;
  dma_diagnostic.state = dma_diagnostic.submitted ?
      XHCI_DMA_DIAG_PENDING : XHCI_DMA_DIAG_FAILED;
  // Allocation/session established; inspect submission separately.
  return true;
}
#endif

#if (ORGOS_DEVELOPMENT)
void xhci_dma_diag_service(void) {
  if (!dma_diagnostic.generation || dma_diagnostic.reclaimed)
    return;
  xhci_device_t *device =
      xhci_downstream_by_slot(dma_diagnostic.slot_id);
  if (!device || device->diagnostic_generation != dma_diagnostic.generation)
    return; // Never attach retained state to a replacement slot.

  dma_buffer_t *buffer = dma_diagnostic.input ?
      &device->bulk_in.buffer : &device->bulk_out.buffer;
  if (dma_diagnostic.submitted && dma_diagnostic.input) {
    xhci_bulk_in_info_t info = device->bulk_in.receiver.info;
    xhci_bulk_in_state_t state = device->bulk_in.receiver.state;
    // Quiesced completion/stop belongs to the existing lifecycle executor.
    if (!device->lifecycle.quiesced)
      state = xhci_downstream_bulk_in_status(device, &info);
    dma_diagnostic.completion_code = info.completion_code;
    dma_diagnostic.event_trb = info.event_parameter;
    dma_diagnostic.event_status = info.event_status;
    dma_diagnostic.residual = info.residual;
    dma_diagnostic.received = info.received;
    if (state == XHCI_BULK_IN_COMPLETE)
      dma_diagnostic.state = XHCI_DMA_DIAG_COMPLETE;
    else if (state == XHCI_BULK_IN_FAILED)
      dma_diagnostic.state = xhci_stopped_code(info.completion_code) ?
          XHCI_DMA_DIAG_CANCELLED :
          (info.completion_code ? XHCI_DMA_DIAG_FAILED :
           XHCI_DMA_DIAG_UNCERTAIN);
    else if (state == XHCI_BULK_IN_PENDING &&
        timer_now_us() - dma_diagnostic_started >=
            XHCI_DMA_DIAG_IN_TIMEOUT_US) {
      dma_diagnostic.timed_out = true;
      dma_diagnostic.state = XHCI_DMA_DIAG_UNCERTAIN;
      // Keep the waiter pending: a late completion or verified Stop
      // Endpoint still resolves this exact TD. No timeout-based release.
    }
  } else if (dma_diagnostic.submitted) {
    xhci_bulk_out_async_info_t *async = &device->bulk_out.async;
    dma_diagnostic.completion_code = async->transfer.completion_code;
    dma_diagnostic.event_trb = async->transfer.event_parameter;
    dma_diagnostic.event_status = async->transfer.event_status;
    dma_diagnostic.residual = async->transfer.event_status & 0x00ffffffU;
    if (async->state == XHCI_BULK_OUT_ASYNC_COMPLETE)
      dma_diagnostic.state = XHCI_DMA_DIAG_COMPLETE;
    else if (async->state == XHCI_BULK_OUT_ASYNC_FAILED)
      dma_diagnostic.state = async->result == XHCI_BULK_OUT_CANCELLED ?
          XHCI_DMA_DIAG_CANCELLED : XHCI_DMA_DIAG_FAILED;
    else if (async->state == XHCI_BULK_OUT_ASYNC_UNCERTAIN) {
      dma_diagnostic.timed_out = async->result == XHCI_BULK_OUT_TIMEOUT;
      dma_diagnostic.state = XHCI_DMA_DIAG_UNCERTAIN;
    }
  }
  dma_diagnostic.cpu_owned = buffer->owner == DMA_OWNER_CPU;
  if (dma_diagnostic.input && dma_diagnostic.cpu_owned &&
      dma_diagnostic.state == XHCI_DMA_DIAG_COMPLETE &&
      !dma_diagnostic.sentinel_checked) {
    const uint8_t *bytes = buffer->virtual;
    for (uint32_t i = 0U; i < dma_diagnostic.received; i++)
      dma_diagnostic.data[i] = bytes[i];
    for (uint64_t i = dma_diagnostic.received;
        i < dma_diagnostic.extent; i++) {
      if (bytes[i] != (uint8_t)(0xa5U ^ i ^ (i >> 8)))
        dma_diagnostic.sentinel_mismatches++;
    }
    dma_diagnostic.sentinel_checked = true;
  }
}
#endif

#if (ORGOS_DEVELOPMENT)
bool xhci_dma_diag_get(xhci_dma_diag_info_t *info) {
  if (!info || !dma_diagnostic.generation)
    return false;
#if ORGOS_DEVELOPMENT
  xhci_dma_diag_service();
#endif
  *info = dma_diagnostic;
  return true;
}
#endif

#if ORGOS_DEVELOPMENT
void xhci_dma_diag_released(uint32_t generation, bool input) {
  if (generation && generation == dma_diagnostic.generation &&
      input == dma_diagnostic.input) {
    dma_diagnostic.reclaimed = true;
    dma_diagnostic.cpu_owned = true;
  }
}
#endif

#endif
