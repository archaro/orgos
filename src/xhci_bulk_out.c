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


static bool xhci_bulk_out_publish(xhci_device_t *device,
    unsigned int index, size_t line);
static bool xhci_bulk_out_owner_valid(const xhci_device_t *device);
// Retire a definitive completion owner before considering DMA reclamation.
// Only a complete transfer of the original TD may proceed to that stage.
static bool xhci_bulk_out_completion_begin(xhci_device_t *device,
    const xhci_event_t *event);
// Called only after the accepted completion's DMA and ring work succeeds.
static void xhci_bulk_out_completion_finish(xhci_device_t *device);
#if (ORGOS_DEVELOPMENT)
static bool xhci_bulk_out_completion_selftest(void);
#endif

static bool xhci_bulk_out_publish(xhci_device_t *device,
    unsigned int index, size_t line) {

  xhci_trb_t *ring = device->bulk_out.ring.virtual;
  uintptr_t address = (uintptr_t)&ring[index];
  address &= ~(uintptr_t)(line - 1U);

  return cache_clean((const void *)address, line);
}

xhci_bulk_out_result_t xhci_downstream_bulk_out(uint8_t slot_id,
    const uint8_t *data, uint32_t length, xhci_bulk_out_info_t *result) {

  if (!result)
    return XHCI_BULK_OUT_NOT_READY;

  *result = (xhci_bulk_out_info_t){0};

  // Use the same submission path as an asynchronous
  // client. The synchronous API differs only in
  // waiting for the definitive outcome.
  xhci_bulk_out_result_t started =
      xhci_bulk_out_async_start(slot_id, data, length);

  if (started != XHCI_BULK_OUT_OK)
    return started;

  for (;;) {
    // Dispatch hardware events, including completions
    // for unrelated active Bulk IN receivers.
    xhci_dispatch_wait_step();

    // Convert dispatched completions into terminal
    // transaction states. This also checks timeouts.
    xhci_bulk_out_async_service();

    xhci_bulk_out_async_info_t state = {0};

    if (!xhci_bulk_out_async_get(slot_id, &state))
      return XHCI_BULK_OUT_EVENT_FAILED;

    *result = state.transfer;

    if (state.state == XHCI_BULK_OUT_ASYNC_COMPLETE ||
        state.state == XHCI_BULK_OUT_ASYNC_FAILED) {

      // Only definitive outcomes may be acknowledged.
      if (!xhci_bulk_out_async_reap(slot_id, &state))
        return XHCI_BULK_OUT_EVENT_FAILED;

      *result = state.transfer;
      return state.result;
    }

    if (state.state == XHCI_BULK_OUT_ASYNC_UNCERTAIN)
      return state.result;

    // An unexpected state is not permission to
    // release transfer ownership.
    if (state.state != XHCI_BULK_OUT_ASYNC_PENDING)
      return XHCI_BULK_OUT_EVENT_FAILED;
  }
}

xhci_bulk_out_result_t xhci_bulk_out_start(
    uint8_t slot_id, const uint8_t *data, uint32_t length, bool diagnostic) {
  const xhci_controller_status_t *health = xhci_controller_status();

  xhci_device_t *device = xhci_downstream_by_slot(slot_id);
  if (!device || !data ||
      (xhci_device_diagnostic_owned(device) && !diagnostic) ||
      device->lifecycle.quiesced ||
      !device->bulk_out.ready || device->bulk_out.active ||
      device->bulk_out.failed ||
      device->bulk_out.async.state != XHCI_BULK_OUT_ASYNC_IDLE ||
      !health->running || !health->verified || health->command_outstanding ||
      health->command_ring_failed || health->dispatch_fault != XHCI_DISPATCH_NONE ||
      device->bulk_out.ring.owner != DMA_OWNER_DEVICE)
    return XHCI_BULK_OUT_NOT_READY;

  if (length == 0U || length > 64U)
    return XHCI_BULK_OUT_INVALID_LENGTH;

  xhci_info_t controller = {0};
  xhci_port_t port = {0};

  if (!xhci_probe(&controller) || !xhci_port_read(device->root_port, &port) ||
      !port.connected || !port.enabled || !port.powered ||
      port.resetting || port.speed != 3U)
    return XHCI_BULK_OUT_NOT_READY;

  cache_info_t cache = {0};

  if (!xhci_cache_get_page_geometry(&cache))
    return XHCI_BULK_OUT_NOT_READY;

  dma_buffer_t *buffer = &device->bulk_out.buffer;
  if (!buffer->pages && !dma_alloc(64U, 64U, buffer))
    return XHCI_BULK_OUT_ALLOCATION_FAILED;

  if (!diagnostic) {
    uint8_t *bytes = buffer->virtual;
    for (uint32_t i = 0U; i < length; i++)
      bytes[i] = data[i];
  }

  if (!dma_begin_device(buffer, DMA_TO_DEVICE))
    return XHCI_BULK_OUT_DMA_FAILED;

  unsigned int index = device->bulk_out.index;
  uint32_t cycle = device->bulk_out.cycle ? XHCI_TRB_CYCLE : 0U;

  xhci_trb_t *ring = device->bulk_out.ring.virtual;
  xhci_trb_t *trb = &ring[index];

  trb->parameter = buffer->bus;
  trb->status = length;
  trb->control = (1U << XHCI_TRB_TYPE_SHIFT) | XHCI_TRB_IOC | cycle;

  xhci_bulk_out_info_t transfer = {
    .slot_id = device->slot_id,
    .endpoint_id = XHCI_BULK_OUT_DCI,
    .transfer_trb = device->bulk_out.ring.bus +
        (uint64_t)index * sizeof(xhci_trb_t),
    .length = length
  };

  if (!xhci_bulk_out_publish(device, index, cache.data_line_size)) {
    device->bulk_out.failed = true;

    if (!dma_end_device(buffer))
      return XHCI_BULK_OUT_DMA_FAILED;

    return XHCI_BULK_OUT_RING_FAILED;
  }

  // Register the completion owner before ringing
  // the endpoint doorbell. No transfer has yet
  // been submitted to the controller.
  xhci_event_waiter_t *waiter = xhci_waiter_register(
      XHCI_TRB_TRANSFER_EVENT, device->slot_id,
      XHCI_BULK_OUT_DCI, transfer.transfer_trb);

  if (!waiter) {
    device->bulk_out.failed = true;

    if (!dma_end_device(buffer))
      return XHCI_BULK_OUT_DMA_FAILED;

    return XHCI_BULK_OUT_EVENT_FAILED;
  }

  device->bulk_out.waiter = waiter;
  device->bulk_out.started_us = timer_now_us();
  device->bulk_out.async = (xhci_bulk_out_async_info_t){
    .state = XHCI_BULK_OUT_ASYNC_PENDING,
    .result = XHCI_BULK_OUT_OK,
    .transfer = transfer
  };

  device->bulk_out.active = true;

  xhci_barrier();

  // EP2 OUT. Return without waiting for completion.
  xhci_write(controller.doorbell_offset +
      4U * device->slot_id, XHCI_BULK_OUT_DCI);

  return XHCI_BULK_OUT_OK;
}

xhci_bulk_out_result_t xhci_bulk_out_async_start(
    uint8_t slot_id, const uint8_t *data, uint32_t length) {
  return xhci_bulk_out_start(slot_id, data, length, false);
}

static bool xhci_bulk_out_owner_valid(const xhci_device_t *device) {

  if (!device || !device->bulk_out.active)
    return false;

  const xhci_event_waiter_t *waiter = device->bulk_out.waiter;

  const xhci_bulk_out_async_info_t *async = &device->bulk_out.async;

  if (!waiter || !waiter->active ||
      (async->state != XHCI_BULK_OUT_ASYNC_PENDING &&
       async->state != XHCI_BULK_OUT_ASYNC_UNCERTAIN))
    return false;

  return waiter->type == XHCI_TRB_TRANSFER_EVENT &&
      waiter->slot_id == device->slot_id &&
      waiter->endpoint_id == XHCI_BULK_OUT_DCI &&
      waiter->trb_address == async->transfer.transfer_trb &&
      async->transfer.slot_id == device->slot_id &&
      async->transfer.endpoint_id == XHCI_BULK_OUT_DCI;
}

bool xhci_bulk_out_owner_pending(const xhci_device_t *device) {
  return xhci_bulk_out_owner_valid(device) &&
      !device->bulk_out.waiter->completed;
}

// Retire a definitive completion owner before considering DMA reclamation.
// Only a complete transfer of the original TD may proceed to that stage.
static bool xhci_bulk_out_completion_begin(xhci_device_t *device,
    const xhci_event_t *event) {
  xhci_bulk_out_async_info_t *async = &device->bulk_out.async;

  xhci_waiter_release(device->bulk_out.waiter);
  device->bulk_out.waiter = NULL;
  device->bulk_out.active = false;

  if (event->completion_code != XHCI_COMPLETION_SUCCESS ||
      event->parameter != async->transfer.transfer_trb ||
      (event->status & 0x00ffffffU) != 0U) {
    device->bulk_out.failed = true;
    async->state = XHCI_BULK_OUT_ASYNC_FAILED;
    async->result = XHCI_BULK_OUT_TRANSFER_FAILED;
    return false;
  }

  return true;
}

// Called only after the accepted completion's DMA and ring work succeeds.
static void xhci_bulk_out_completion_finish(xhci_device_t *device) {
  xhci_bulk_out_async_info_t *async = &device->bulk_out.async;
  if (async->state == XHCI_BULK_OUT_ASYNC_UNCERTAIN) {
    // A late completion resolves DMA ownership, but does not authorise
    // an automatic retry or replace the caller's earlier failure result.
    device->bulk_out.failed = true;
    async->state = XHCI_BULK_OUT_ASYNC_FAILED;
    return;
  }
  async->state = XHCI_BULK_OUT_ASYNC_COMPLETE;
  async->result = XHCI_BULK_OUT_OK;
}

void xhci_bulk_out_async_service(void) {
  const xhci_controller_status_t *health = xhci_controller_status();
  for (unsigned int i = 1U; i < XHCI_MAX_DEVICES; i++) {
    xhci_device_t *device = xhci_device_at(i);
    xhci_bulk_out_async_info_t *async =
        &device->bulk_out.async;

    if (async->state != XHCI_BULK_OUT_ASYNC_PENDING &&
        async->state != XHCI_BULK_OUT_ASYNC_UNCERTAIN)
      continue;

    xhci_event_waiter_t *waiter =
        device->bulk_out.waiter;

    // An unresolved transfer must never be treated
    // as an idle endpoint or a reusable DMA buffer.
    if (!waiter || !waiter->active) {
      device->bulk_out.failed = true;
      async->state = XHCI_BULK_OUT_ASYNC_UNCERTAIN;
      async->result = XHCI_BULK_OUT_EVENT_FAILED;
      continue;
    }

    uint64_t elapsed = timer_now_us() - device->bulk_out.started_us;

    if (!waiter->completed) {
      if (async->state == XHCI_BULK_OUT_ASYNC_PENDING) {
        xhci_bulk_out_result_t failure = XHCI_BULK_OUT_OK;

        if (health->dispatch_fault != XHCI_DISPATCH_NONE) {
          failure = XHCI_BULK_OUT_EVENT_FAILED;
        } else {
          xhci_info_t controller = {0};
          if (!xhci_probe(&controller)) {
            failure = XHCI_BULK_OUT_EVENT_FAILED;
          } else {
            uint32_t status = xhci_read(
                controller.capability_length + XHCI_USBSTS);
            async->transfer.controller_status = status;
            if (status & (XHCI_STS_HALTED | XHCI_STS_HOST_ERROR))
              failure = XHCI_BULK_OUT_EVENT_FAILED;
          }
        }

        if (failure != XHCI_BULK_OUT_OK ||
            elapsed >= XHCI_TRANSFER_TIMEOUT_US) {

          // An error or timeout does not prove that
          // the hardware has relinquished ownership.
          device->bulk_out.failed = true;
          async->state = XHCI_BULK_OUT_ASYNC_UNCERTAIN;
          async->result = failure != XHCI_BULK_OUT_OK ?
              failure : XHCI_BULK_OUT_TIMEOUT;
          async->transfer.elapsed_us = elapsed;
        }
      }

      continue;
    }

    xhci_event_t event = waiter->event;

    async->transfer.completion_code = event.completion_code;
    async->transfer.event_parameter = event.parameter;
    async->transfer.event_status = event.status;
    async->transfer.elapsed_us = elapsed;

    xhci_info_t controller = {0};

    if (xhci_probe(&controller)) {
      async->transfer.controller_status =
          xhci_read(controller.capability_length + XHCI_USBSTS);
    }

    // A nonzero residual is a definitive failure, even with Success.
    // Keep failed transfers on the existing fail-closed ownership path.
    if (!xhci_bulk_out_completion_begin(device, &event))
      continue;

    if (!dma_end_device(&device->bulk_out.buffer)) {
      device->bulk_out.failed = true;
      async->state = XHCI_BULK_OUT_ASYNC_FAILED;
      async->result = XHCI_BULK_OUT_DMA_FAILED;
      continue;
    }

    cache_info_t cache = {0};

    if (!xhci_cache_get_page_geometry(&cache)) {
      device->bulk_out.failed = true;
      async->state = XHCI_BULK_OUT_ASYNC_FAILED;
      async->result = XHCI_BULK_OUT_RING_FAILED;
      continue;
    }

    xhci_trb_t *ring = device->bulk_out.ring.virtual;

    // Once a transfer in the new cycle completes,
    // the controller has passed the old Link TRB.
    if (device->bulk_out.wrap_pending) {
      xhci_trb_t *link = &ring[XHCI_RING_TRBS - 1U];

      link->control =
          (link->control & ~XHCI_TRB_CYCLE) |
          (device->bulk_out.cycle ? XHCI_TRB_CYCLE : 0U);

      if (!xhci_bulk_out_publish(device,
              XHCI_RING_TRBS - 1U, cache.data_line_size)) {
        device->bulk_out.failed = true;
        async->state = XHCI_BULK_OUT_ASYNC_FAILED;
        async->result = XHCI_BULK_OUT_RING_FAILED;
        continue;
      }

      device->bulk_out.wrap_pending = false;
    }

    device->bulk_out.index++;

    if (device->bulk_out.index == XHCI_RING_TRBS - 1U) {
      device->bulk_out.index = 0U;
      device->bulk_out.cycle ^= 1U;
      device->bulk_out.wrap_pending = true;
    }

    xhci_bulk_out_completion_finish(device);
  }
}

bool xhci_bulk_out_async_get(uint8_t slot_id,
    xhci_bulk_out_async_info_t *info) {

  if (!info)
    return false;

  *info = (xhci_bulk_out_async_info_t){0};

  xhci_device_t *device = xhci_downstream_by_slot(slot_id);
  if (!device)
    return false;

  *info = device->bulk_out.async;
  return true;
}

bool xhci_bulk_out_async_reap(uint8_t slot_id,
    xhci_bulk_out_async_info_t *info) {

  if (!info)
    return false;

  *info = (xhci_bulk_out_async_info_t){0};

  xhci_device_t *device = xhci_downstream_by_slot(slot_id);
  if (!device || xhci_device_diagnostic_owned(device))
    return false;

  xhci_bulk_out_async_state_t state = device->bulk_out.async.state;

  if ((state != XHCI_BULK_OUT_ASYNC_COMPLETE &&
       state != XHCI_BULK_OUT_ASYNC_FAILED) ||
      device->bulk_out.active || device->bulk_out.waiter)
    return false;

  *info = device->bulk_out.async;
  device->bulk_out.async = (xhci_bulk_out_async_info_t){0};
  device->bulk_out.started_us = 0ULL;

  return true;
}

bool xhci_bulk_out_stop_reconcile(xhci_device_t *device,
    const xhci_stop_event_state_t *stop, bool endpoint_stopped) {

  if (!device || !stop || !endpoint_stopped || stop->armed ||
      !stop->received || stop->slot_id != device->slot_id ||
      stop->endpoint_id != XHCI_BULK_OUT_DCI || stop->trb_address == 0U ||
      !xhci_stopped_code(stop->completion_code) ||
      !xhci_bulk_out_owner_valid(device))
    return false;

  xhci_event_waiter_t *waiter = device->bulk_out.waiter;

  // A waiter completed during Stop Endpoint must
  // still identify the original Bulk OUT TD.
  // Never release ownership on inconsistent data.
  if (waiter->completed &&
      !xhci_waiter_matches(waiter, &waiter->event, XHCI_BULK_OUT_DCI))
    return false;

  xhci_bulk_out_async_info_t *async = &device->bulk_out.async;

  // The original TD may have completed before
  // Stop Endpoint took effect. Preserve its
  // completion evidence if it was received.
  if (waiter->completed) {
    async->transfer.completion_code = waiter->event.completion_code;
    async->transfer.event_parameter = waiter->event.parameter;
    async->transfer.event_status = waiter->event.status;
  } else {
    async->transfer.completion_code = stop->completion_code;
    async->transfer.event_parameter = stop->trb_address;
  }

  // Stop Endpoint has been verified and the
  // controller is no longer executing this
  // endpoint. Its waiter can now be retired.
  //
  // The DMA buffer remains device-owned until
  // Disable Slot succeeds.
  xhci_waiter_release(waiter);
  device->bulk_out.waiter = NULL;

  device->bulk_out.active = false;
  device->bulk_out.failed = true;

  async->state = XHCI_BULK_OUT_ASYNC_FAILED;
  async->result = XHCI_BULK_OUT_CANCELLED;

  return true;
}

#if (ORGOS_DEVELOPMENT)
static bool xhci_bulk_out_completion_selftest(void) {
  // Share the async service's validation and terminal-state decisions.
  // Neither helper performs hardware access, DMA work or ring scheduling.
  static xhci_device_t sample;
  const struct {
    xhci_bulk_out_async_state_t initial;
    uint64_t trb;
    uint8_t code;
    uint32_t residual;
    bool accepted;
  } cases[] = {
    {XHCI_BULK_OUT_ASYNC_PENDING, 0x1000ULL, XHCI_COMPLETION_SUCCESS, 0U, true},
    {XHCI_BULK_OUT_ASYNC_PENDING, 0x1000ULL, XHCI_COMPLETION_SUCCESS, 1U, false},
    {XHCI_BULK_OUT_ASYNC_PENDING, 0x1000ULL, XHCI_COMPLETION_SUCCESS, 0x00800000U, false},
    {XHCI_BULK_OUT_ASYNC_PENDING, 0x1000ULL, XHCI_COMPLETION_SUCCESS, 0x00ffffffU, false},
    {XHCI_BULK_OUT_ASYNC_PENDING, 0x1010ULL, XHCI_COMPLETION_SUCCESS, 0U, false},
    {XHCI_BULK_OUT_ASYNC_PENDING, 0x1000ULL, 6U, 0U, false},
    {XHCI_BULK_OUT_ASYNC_PENDING, 0x1000ULL, 13U, 0U, false},
    {XHCI_BULK_OUT_ASYNC_UNCERTAIN, 0x1000ULL, XHCI_COMPLETION_SUCCESS, 0U, true},
    {XHCI_BULK_OUT_ASYNC_UNCERTAIN, 0x1000ULL, XHCI_COMPLETION_SUCCESS, 1U, false}
  };

  for (unsigned int i = 0U; i < sizeof(cases) / sizeof(cases[0]); i++) {
    xhci_event_waiter_t waiter = {
      .active = true, .completed = true,
      .type = XHCI_TRB_TRANSFER_EVENT,
      .slot_id = 2U, .endpoint_id = XHCI_BULK_OUT_DCI,
      .trb_address = 0x1000ULL
    };
    bool uncertain = cases[i].initial == XHCI_BULK_OUT_ASYNC_UNCERTAIN;
    sample = (xhci_device_t){0};
    sample.slot_id = 2U;
    sample.bulk_out.active = true;
    sample.bulk_out.failed = uncertain;
    sample.bulk_out.waiter = &waiter;
    sample.bulk_out.buffer.owner = DMA_OWNER_DEVICE;
    sample.bulk_out.index = 4U;
    sample.bulk_out.async = (xhci_bulk_out_async_info_t){
      .state = cases[i].initial,
      .result = uncertain ? XHCI_BULK_OUT_TIMEOUT : XHCI_BULK_OUT_OK,
      .transfer = {.transfer_trb = 0x1000ULL, .length = 4U}
    };
    xhci_event_t event = {
      .type = XHCI_TRB_TRANSFER_EVENT, .slot_id = 2U,
      .parameter = cases[i].trb, .completion_code = cases[i].code,
      // The completion code occupies the high byte, outside the residual.
      .status = ((uint32_t)cases[i].code << 24U) | cases[i].residual
    };
    bool accepted = xhci_bulk_out_completion_begin(&sample, &event);
    if (accepted != cases[i].accepted || waiter.active || waiter.completed ||
        sample.bulk_out.waiter || sample.bulk_out.active ||
        sample.bulk_out.buffer.owner != DMA_OWNER_DEVICE ||
        sample.bulk_out.index != 4U)
      return false;

    if (accepted) {
      // In the live service, DMA reclamation and ring updates must succeed
      // between these two phases. This test performs neither operation.
      if (sample.bulk_out.async.state != cases[i].initial)
        return false;
      xhci_bulk_out_completion_finish(&sample);
    }
    xhci_bulk_out_async_state_t expected = accepted && !uncertain ?
        XHCI_BULK_OUT_ASYNC_COMPLETE : XHCI_BULK_OUT_ASYNC_FAILED;
    xhci_bulk_out_result_t result = !accepted ? XHCI_BULK_OUT_TRANSFER_FAILED :
        (uncertain ? XHCI_BULK_OUT_TIMEOUT : XHCI_BULK_OUT_OK);
    if (sample.bulk_out.async.state != expected ||
        sample.bulk_out.async.result != result ||
        sample.bulk_out.failed != (expected == XHCI_BULK_OUT_ASYNC_FAILED) ||
        sample.bulk_out.buffer.owner != DMA_OWNER_DEVICE)
      return false;
  }
  return true;
}
#endif

#if (ORGOS_DEVELOPMENT)
bool xhci_bulk_out_stop_selftest(void) {
  if (!xhci_bulk_out_completion_selftest())
    return false;

  // Keep the synthetic device off the kernel stack.
  // No real DMA operations are performed.
  static xhci_device_t sample;

  sample = (xhci_device_t){0};

  xhci_event_waiter_t waiter = {
    .active = true,
    .type = XHCI_TRB_TRANSFER_EVENT,
    .slot_id = 2U,
    .endpoint_id = XHCI_BULK_OUT_DCI,
    .trb_address = 0x1000ULL
  };

  sample.slot_id = 2U;
  sample.bulk_out.active = true;
  sample.bulk_out.waiter = &waiter;
  sample.bulk_out.buffer.owner = DMA_OWNER_DEVICE;

  sample.bulk_out.async = (xhci_bulk_out_async_info_t){
    .state = XHCI_BULK_OUT_ASYNC_PENDING,
    .transfer = {
      .slot_id = 2U,
      .endpoint_id = XHCI_BULK_OUT_DCI,
      .transfer_trb = 0x1000ULL,
      .length = 4U
    }
  };

  xhci_stop_event_state_t stop = {
    .received = true,
    .slot_id = 2U,
    .endpoint_id = XHCI_BULK_OUT_DCI,
    .completion_code = XHCI_COMPLETION_STOPPED_LENGTH_INVALID,
    .trb_address = 0x1010ULL
  };

  if (!xhci_bulk_out_owner_pending(&sample))
    return false;

  // A stopped event alone is insufficient.
  if (xhci_bulk_out_stop_reconcile(&sample, &stop, false))
    return false;

  if (!sample.bulk_out.active || !waiter.active)
    return false;

  // No stopped event means no cancellation proof.
  stop.received = false;

  if (xhci_bulk_out_stop_reconcile(&sample, &stop, true))
    return false;

  stop.received = true;
  stop.completion_code = XHCI_COMPLETION_SUCCESS;

  if (xhci_bulk_out_stop_reconcile(&sample, &stop, true))
    return false;

  // A verified endpoint stop permits ownership
  // reconciliation, but not DMA reclamation.
  stop.completion_code = XHCI_COMPLETION_STOPPED_LENGTH_INVALID;

  if (!xhci_bulk_out_stop_reconcile(&sample, &stop, true))
    return false;

  if (sample.bulk_out.active || !sample.bulk_out.failed ||
      sample.bulk_out.waiter || waiter.active ||
      sample.bulk_out.async.state != XHCI_BULK_OUT_ASYNC_FAILED ||
      sample.bulk_out.async.result != XHCI_BULK_OUT_CANCELLED ||
      sample.bulk_out.buffer.owner != DMA_OWNER_DEVICE)
    return false;

  // The same ownership cannot be retired twice.
  if (xhci_bulk_out_stop_reconcile(&sample, &stop, true))
    return false;

  // A stopped Transfer Event matching the current
  // TD must also be recorded, not just a forced
  // event referring to a later dequeue position.
  xhci_stop_event_state_t captured = {
    .armed = true,
    .slot_id = 2U,
    .endpoint_id = XHCI_BULK_OUT_DCI
  };

  xhci_event_t event = {
    .type = XHCI_TRB_TRANSFER_EVENT,
    .slot_id = 2U,
    .completion_code = XHCI_COMPLETION_STOPPED,
    .parameter = 0x1000ULL
  };

  if (xhci_stop_event_record(&captured, &event, 3U))
    return false;

  if (!xhci_stop_event_record(&captured, &event, XHCI_BULK_OUT_DCI))
    return false;

  if (!captured.received || captured.trb_address != 0x1000ULL ||
      captured.completion_code != XHCI_COMPLETION_STOPPED)
    return false;

  if (xhci_stop_event_record(&captured, &event, XHCI_BULK_OUT_DCI))
    return false;

  return true;
}
#endif

