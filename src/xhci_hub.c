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

static bool hub_interrupt_attempted;
static xhci_hub_notify_info_t hub_notify_info;
static xhci_event_waiter_t *hub_notify_waiter;
static bool hub_notify_started;

static bool xhci_hub_notify_publish(unsigned int index, size_t line);
static bool xhci_hub_notify_advance(size_t line);
static xhci_hub_notify_result_t xhci_hub_notify_arm(void);

xhci_interrupt_config_result_t xhci_hub_interrupt_configure(uint8_t address,
    uint16_t mps, uint8_t interval, xhci_interrupt_config_info_t *info) {
  const xhci_controller_status_t *health = xhci_controller_status();

  if (!info)
    return XHCI_INTERRUPT_CONFIG_NOT_READY;

  *info = (xhci_interrupt_config_info_t){0};
  info->command_result = XHCI_COMMAND_UNAVAILABLE;
  if (hub_interrupt_attempted)
    return XHCI_INTERRUPT_CONFIG_ALREADY_ATTEMPTED;

  xhci_device_t *device = xhci_internal_hub();
  if (!xhci_internal_hub_configured() || !device->prepared || !device->addressed ||
      device->slot_id == 0U || !health->running || !health->verified ||
      health->command_outstanding || health->command_ring_failed ||
      device->ep0.active || device->ep0.failed)
    return XHCI_INTERRUPT_CONFIG_NOT_READY;

  // This implementation supports a High-Speed hub.
  // Interrupt-IN endpoint addresses are 0x81..0x8f.
  if (device->speed != 3U || (address & 0xf0U) != 0x80U ||
      (address & 0x0fU) == 0U || mps == 0U || mps > 64U ||
      interval == 0U || interval > 16U)
    return XHCI_INTERRUPT_CONFIG_INVALID_ENDPOINT;

  uint8_t dci = (uint8_t)(2U * (address & 0x0fU) + 1U);
  if (device->context_size != 32U && device->context_size != 64U)
    return XHCI_INTERRUPT_CONFIG_NOT_READY;

  if (device->input.owner != DMA_OWNER_DEVICE ||
      device->output.owner != DMA_OWNER_DEVICE)
    return XHCI_INTERRUPT_CONFIG_NOT_READY;

  cache_info_t cache;
  if (!xhci_cache_get_page_geometry(&cache))
    return XHCI_INTERRUPT_CONFIG_DMA_FAILED;

  // Do not retry after a partially completed operation.
  hub_interrupt_attempted = true;

  if (!xhci_bulk_ring_init(&device->interrupt.ring))
    return XHCI_INTERRUPT_CONFIG_ALLOCATION_FAILED;

  if (!dma_alloc(mps, 64U, &device->interrupt.buffer))
    return XHCI_INTERRUPT_CONFIG_ALLOCATION_FAILED;

  uint32_t size = device->context_size;
  uint8_t *input = device->input.virtual;
  uint8_t *output = device->output.virtual;
  uint32_t *control = (uint32_t *)input;
  uint32_t *slot = (uint32_t *)(input + size);
  uint32_t *endpoint = (uint32_t *)(input + (dci + 1U) * size);

  // Include the Slot Context and the new endpoint.
  control[0] = 0U;
  control[1] = 1U | (1U << dci);
  // Context Entries identifies the highest valid DCI.
  slot[0] = (slot[0] & ~(0x1fU << 27)) | ((uint32_t)dci << 27);

  // High-Speed bInterval is an exponent.
  // xHCI stores the exponent minus one.
  uint8_t xhci_interval = interval - 1U;
  uint64_t dequeue = device->interrupt.ring.bus | 1ULL;

  // Endpoint Context DW0: polling interval.
  endpoint[0] = (uint32_t)xhci_interval << 16;

  // Endpoint Context DW1: interrupt-IN, CErr 3,
  // no bursting, maximum packet size from descriptor.
  endpoint[1] = ((uint32_t)mps << 16) |
      (XHCI_EP_TYPE_INTERRUPT_IN << 3) | (3U << 1);

  // Endpoint Context DW2/DW3: transfer ring and DCS.
  endpoint[2] = (uint32_t)dequeue;
  endpoint[3] = (uint32_t)(dequeue >> 32);

  // Max ESIT Payload = one maximum-sized packet.
  // Average TRB Length = one maximum-sized packet.
  endpoint[4] = ((uint32_t)mps << 16) | mps;

  info->slot_id = device->slot_id;
  info->endpoint_id = dci;
  info->interval = xhci_interval;
  info->ring = device->interrupt.ring.bus;

  // Publish the transfer ring before configuring
  // the endpoint that will reference it.
  if (!dma_begin_device( &device->interrupt.ring, DMA_BIDIRECTIONAL))
    return XHCI_INTERRUPT_CONFIG_DMA_FAILED;

  // Publish the Input Context, including the new
  // endpoint entry and updated Slot Context.
  if (!cache_clean(input, (dci + 2U) * size))
    return XHCI_INTERRUPT_CONFIG_DMA_FAILED;

  xhci_barrier();

  xhci_trb_t command = {
    .parameter = device->input.bus,
    .status = 0U,
    .control = (XHCI_TRB_CONFIGURE_ENDPOINT << XHCI_TRB_TYPE_SHIFT) |
        ((uint32_t)device->slot_id << 24)
  };

  xhci_command_completion_t completion = {0};
  xhci_command_result_t result = xhci_command_submit(&command, &completion);

  info->command_result = result;
  info->completion_code = completion.completion_code;

  if (result != XHCI_COMMAND_OK || completion.slot_id != device->slot_id)
    return XHCI_INTERRUPT_CONFIG_COMMAND_FAILED;

  // Inspect the controller-owned Output Context.
  if (!cache_invalidate(output, (dci + 1U) * size))
    return XHCI_INTERRUPT_CONFIG_DMA_FAILED;

  uint32_t *output_slot = (uint32_t *)output;
  uint32_t *output_endpoint = (uint32_t *)(output + dci * size);
  if (((output_slot[0] >> 27) & 0x1fU) != dci ||
      (output_endpoint[0] & 0x07U) != 1U ||
      ((output_endpoint[0] >> 16) & 0xffU) != xhci_interval ||
      ((output_endpoint[1] >> 16) & 0xffffU) != mps ||
      ((output_endpoint[1] >> 3) & 0x07U) != XHCI_EP_TYPE_INTERRUPT_IN)
    return XHCI_INTERRUPT_CONFIG_VERIFY_FAILED;

  device->interrupt.dci = dci;
  device->interrupt.mps = mps;
  device->interrupt.ready = true;
  device->interrupt.index = 0U;
  device->interrupt.cycle = 1U;
  device->interrupt.wrap_pending = false;
  return XHCI_INTERRUPT_CONFIG_OK;
}

bool xhci_hub_notify_get_info(xhci_hub_notify_info_t *info) {
  if (!info)
    return false;

  *info = hub_notify_info;
  return hub_notify_started;
}

static bool xhci_hub_notify_publish(unsigned int index, size_t line) {
  xhci_trb_t *ring = xhci_internal_hub()->interrupt.ring.virtual;
  uintptr_t address = (uintptr_t)&ring[index];
  address &= ~(uintptr_t)(line - 1U);

  return cache_clean((const void *)address, line);
}

static bool xhci_hub_notify_advance(size_t line) {
  xhci_device_t *device = xhci_internal_hub();
  xhci_trb_t *ring = device->interrupt.ring.virtual;

  // The first completed TRB in a new cycle proves
  // that the controller traversed the old Link TRB.
  if (device->interrupt.wrap_pending) {
    xhci_trb_t *link = &ring[XHCI_RING_TRBS - 1U];
    link->control = (link->control & ~XHCI_TRB_CYCLE) |
        (device->interrupt.cycle ? XHCI_TRB_CYCLE : 0U);

    if (!xhci_hub_notify_publish(
        XHCI_RING_TRBS - 1U, line))
      return false;

    device->interrupt.wrap_pending = false;
  }

  device->interrupt.index++;
  if (device->interrupt.index == XHCI_RING_TRBS - 1U) {
    device->interrupt.index = 0U;
    device->interrupt.cycle ^= 1U;
    device->interrupt.wrap_pending = true;
    hub_notify_info.ring_wraps++;
  }

  return true;
}

static xhci_hub_notify_result_t xhci_hub_notify_arm(void) {
  const xhci_controller_status_t *health = xhci_controller_status();
  xhci_device_t *device = xhci_internal_hub();
  if (!device->interrupt.ready || !health->running ||
      !health->verified || health->dispatch_fault != XHCI_DISPATCH_NONE ||
      device->interrupt.ring.owner != DMA_OWNER_DEVICE)
    return XHCI_HUB_NOTIFY_NOT_READY;

  cache_info_t cache;
  if (!xhci_cache_get_page_geometry(&cache))
    return XHCI_HUB_NOTIFY_NOT_READY;

  // Verify controller access before submitting a transfer.
  xhci_info_t controller;
  if (!xhci_probe(&controller))
    return XHCI_HUB_NOTIFY_NOT_READY;

  dma_buffer_t *buffer = &device->interrupt.buffer;
  if (!dma_begin_device(buffer, DMA_FROM_DEVICE))
    return XHCI_HUB_NOTIFY_DMA_FAILED;

  // Submit one TD at the current producer position.
  unsigned int index = device->interrupt.index;
  uint32_t cycle = device->interrupt.cycle ? XHCI_TRB_CYCLE : 0U;

  xhci_trb_t *ring = device->interrupt.ring.virtual;
  xhci_trb_t *trb = &ring[index];
  trb->parameter = buffer->bus;
  trb->status = device->interrupt.mps;
  trb->control = (1U << XHCI_TRB_TYPE_SHIFT) | XHCI_TRB_IOC | cycle;
  if (!xhci_hub_notify_publish(index, cache.data_line_size)) {
    dma_end_device(buffer);
    return XHCI_HUB_NOTIFY_RING_FAILED;
  }

  uint64_t trb_address = device->interrupt.ring.bus +
      (uint64_t)index * sizeof(xhci_trb_t);
  hub_notify_waiter = xhci_waiter_register(XHCI_TRB_TRANSFER_EVENT,
      device->slot_id, device->interrupt.dci, trb_address);
  if (!hub_notify_waiter) {
    dma_end_device(buffer);
    return XHCI_HUB_NOTIFY_WAITER_FAILED;
  }

  hub_notify_info.state = XHCI_HUB_NOTIFY_PENDING;
  hub_notify_info.slot_id = device->slot_id;
  hub_notify_info.endpoint_id = device->interrupt.dci;
  hub_notify_info.transfer_trb = trb_address;
  hub_notify_started = true;

  xhci_barrier();

  xhci_write(controller.doorbell_offset +
      4U * device->slot_id, device->interrupt.dci);

  return XHCI_HUB_NOTIFY_OK;
}

xhci_hub_notify_result_t xhci_hub_notify_start(void) {
  if (hub_notify_started)
    return XHCI_HUB_NOTIFY_ALREADY_STARTED;

  return xhci_hub_notify_arm();
}

void xhci_hub_notify_service(void) {
  const xhci_controller_status_t *health = xhci_controller_status();
  if (!hub_notify_started || hub_notify_info.state != XHCI_HUB_NOTIFY_PENDING)
    return;

  if (health->dispatch_fault != XHCI_DISPATCH_NONE) {
    hub_notify_info.state = XHCI_HUB_NOTIFY_FAILED;
    return;
  }

  if (!hub_notify_waiter || !hub_notify_waiter->completed)
    return;

  xhci_event_t event = hub_notify_waiter->event;
  xhci_waiter_release(hub_notify_waiter);
  hub_notify_waiter = NULL;
  hub_notify_info.completion_code = event.completion_code;
  uint32_t residual = event.status & 0x00ffffffU;
  uint32_t requested = xhci_internal_hub()->interrupt.mps;
  if (event.completion_code != XHCI_COMPLETION_SUCCESS &&
      event.completion_code != XHCI_COMPLETION_SHORT_PACKET) {
    hub_notify_info.state = XHCI_HUB_NOTIFY_FAILED;
    return;
  }

  if (residual > requested ||
      (event.completion_code == XHCI_COMPLETION_SUCCESS && residual != 0U)) {
    hub_notify_info.state = XHCI_HUB_NOTIFY_FAILED;
    return;
  }

  dma_buffer_t *buffer = &xhci_internal_hub()->interrupt.buffer;
  if (!dma_end_device(buffer)) {
    hub_notify_info.state = XHCI_HUB_NOTIFY_FAILED;
    return;
  }

  uint32_t received = requested - residual;
  if (received == 0U || received > 2U) {
    hub_notify_info.state = XHCI_HUB_NOTIFY_FAILED;
    return;
  }

  const uint8_t *data = buffer->virtual;
  uint16_t changes = data[0];
  if (received == 2U)
    changes |= (uint16_t)data[1] << 8;

  hub_notify_info.changes = changes;
  hub_notify_info.length = (uint8_t)received;
  hub_notify_info.notifications++;

  cache_info_t cache;
  if (!xhci_cache_get_page_geometry(&cache) ||
      !xhci_hub_notify_advance(cache.data_line_size)) {
    hub_notify_info.state = XHCI_HUB_NOTIFY_FAILED;
    return;
  }

  // Retain the completed notification until the
  // corresponding hub status has been processed.
  hub_notify_info.state = XHCI_HUB_NOTIFY_COMPLETE;
}

xhci_hub_notify_result_t xhci_hub_notify_resume(void) {
  if (!hub_notify_started ||
      hub_notify_info.state != XHCI_HUB_NOTIFY_COMPLETE)
    return XHCI_HUB_NOTIFY_NOT_READY;

  return xhci_hub_notify_arm();
}

