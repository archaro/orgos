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


static bool xhci_ep0_publish(xhci_device_t *device,
    unsigned int first, unsigned int count, size_t line);
static bool xhci_ep0_link_update(xhci_device_t *device, size_t line);
static bool xhci_ep0_prepare(xhci_device_t *device,
    unsigned int count, size_t line);
static bool xhci_ep0_advance(xhci_device_t *device,
    unsigned int count, size_t line);
static void xhci_ep0_mark_uncertain(xhci_device_t *device);
static xhci_control_result_t xhci_control_transfer( xhci_device_t *device,
    const xhci_setup_packet_t *setup, xhci_control_info_t *result);
static xhci_ep0_recovery_t xhci_ep0_recovery_classify(
    const xhci_ep0_completion_t *owner, bool failed,
    bool active, uint8_t state);

static bool xhci_ep0_publish(xhci_device_t *device,
    unsigned int first, unsigned int count, size_t line) {

  xhci_trb_t *ring = device->ep0.ring.virtual;
  uintptr_t start = (uintptr_t)&ring[first];
  uintptr_t end = (uintptr_t)&ring[first + count];

  start &= ~(uintptr_t)(line - 1U);
  end = (end + line - 1U) & ~(uintptr_t)(line - 1U);

  return cache_clean((const void *)start, end - start);
}

static bool xhci_ep0_link_update(xhci_device_t *device, size_t line) {
  xhci_trb_t *ring = device->ep0.ring.virtual;
  xhci_trb_t *link = &ring[XHCI_RING_TRBS - 1U];

  link->control = (link->control & ~XHCI_TRB_CYCLE) |
      (device->ep0.cycle ? XHCI_TRB_CYCLE : 0U);

  return xhci_ep0_publish(device, XHCI_RING_TRBS - 1U, 1U, line);
}

static bool xhci_ep0_prepare(xhci_device_t *device,
    unsigned int count, size_t line) {

  const unsigned int usable = XHCI_RING_TRBS - 1U;

  if (count == 0U || count > usable || device->ep0.wrap_pending)
    return false;

  if (device->ep0.index + count <= usable)
    return true;

  // Fill the remaining ring entries with transfer No Ops.
  xhci_trb_t *ring = device->ep0.ring.virtual;
  unsigned int first = device->ep0.index;

  for (unsigned int i = first; i < usable; i++) {
    ring[i].parameter = 0U;
    ring[i].status = 0U;
    ring[i].control = (XHCI_TRB_NOOP_TRANSFER << XHCI_TRB_TYPE_SHIFT) |
        (device->ep0.cycle ? XHCI_TRB_CYCLE : 0U);
  }

  if (!xhci_ep0_publish(device, first, usable - first, line))
    return false;

  // The old-cycle Link TRB must remain valid until
  // the controller has followed it.
  device->ep0.index = 0U;
  device->ep0.cycle ^= 1U;
  device->ep0.wrap_pending = true;

  return true;
}

static bool xhci_ep0_advance(xhci_device_t *device,
    unsigned int count, size_t line) {
  const unsigned int usable = XHCI_RING_TRBS - 1U;

  device->ep0.index += count;
  if (device->ep0.index > usable)
    return false;

  if (device->ep0.wrap_pending) {
    device->ep0.wrap_pending = false;
    if (!xhci_ep0_link_update(device, line))
      return false;
  }

  if (device->ep0.index == usable) {
    device->ep0.index = 0U;
    device->ep0.cycle ^= 1U;
    if (!xhci_ep0_link_update(device, line))
      return false;
  }

  return true;
}

static void xhci_ep0_mark_uncertain(xhci_device_t *device) {
  device->ep0.failed = true;
  device->ep0.active = false;
  device->ep0.completion.uncertain = true;

  // Normally the waiter has not completed yet.
  // Also handle a completion already dispatched
  // at the boundary of the timeout.
  (void)xhci_ep0_late_reconcile(&device->ep0.completion,
      device->ep0.completion.waiter);
}

static uint64_t last_operation;

static xhci_control_result_t control_start(xhci_device_t *device,
    const xhci_setup_packet_t *setup, xhci_control_ref_t *created,
    xhci_control_info_t *result) {
  const xhci_controller_status_t *health = xhci_controller_status();

  if (created) *created=(xhci_control_ref_t){0};
  if (result) *result=(xhci_control_info_t){0};
  if (!result || !created || last_operation==UINT64_MAX)
    return XHCI_CONTROL_NOT_READY;

  if (!device || !setup || setup->length > XHCI_CONTROL_MAX_DATA)
    return XHCI_CONTROL_NOT_READY;

  if (setup->length != 0U && !(setup->request_type & 0x80U))
    return XHCI_CONTROL_NOT_READY;

  bool has_data = setup->length != 0U;
  unsigned int count = has_data ? 3U : 2U;
  if (!device->addressed || !device->prepared || device->slot_id == 0U ||
      !health->running || !health->verified || health->command_outstanding ||
      health->command_ring_failed || device->ep0.active || device->ep0.failed ||
      device->ep0.operation.id || device->lifecycle.quiesced ||
      health->dispatch_fault!=XHCI_DISPATCH_NONE)
    return XHCI_CONTROL_NOT_READY;

  if (device->ep0.ring.owner != DMA_OWNER_DEVICE)
    return XHCI_CONTROL_NOT_READY;

  // The upstream root port must remain operational.
  xhci_info_t controller;
  xhci_port_t port;
  if (!xhci_probe(&controller) ||
      !xhci_port_read(device->root_port, &port) ||
      !port.connected || !port.enabled || !port.powered ||
      port.resetting || port.speed != 3U)
    return XHCI_CONTROL_NOT_READY;

  cache_info_t cache;
  if (!xhci_cache_get_page_geometry(&cache))
    return XHCI_CONTROL_NOT_READY;

  // A new control-transfer attempt has passed the
  // controller and endpoint readiness checks.
  // Preserve evidence from the previous transfer
  // when an operation is rejected before this point.
  device->ep0.completion = (xhci_ep0_completion_t){0};

  dma_buffer_t *buffer = &device->ep0.buffer;
  if (has_data) {
    if (!buffer->pages && !dma_alloc(XHCI_CONTROL_MAX_DATA, 64U, buffer))
      return XHCI_CONTROL_ALLOCATION_FAILED;

    if (!dma_begin_device(buffer, DMA_FROM_DEVICE))
      return XHCI_CONTROL_DMA_FAILED;
  }

  if (!xhci_ep0_prepare(device, count, cache.data_line_size)) {
    device->ep0.failed = true;
    if (has_data)
      dma_end_device(buffer);
    return XHCI_CONTROL_RING_FAILED;
  }

  unsigned int first = device->ep0.index;
  uint32_t cycle_bit = device->ep0.cycle ? XHCI_TRB_CYCLE : 0U;
  xhci_trb_t *ring = device->ep0.ring.virtual;

  uint64_t packet = (uint64_t)setup->request_type |
      ((uint64_t)setup->request << 8) | ((uint64_t)setup->value << 16) |
      ((uint64_t)setup->index << 32) | ((uint64_t)setup->length << 48);
  ring[first].parameter = packet;
  ring[first].status = 8U;
  ring[first].control =
      (XHCI_TRB_SETUP_STAGE << XHCI_TRB_TYPE_SHIFT) | XHCI_TRB_IDT |
      (has_data ? XHCI_TRB_TRT_IN : 0U) | cycle_bit;

  if (has_data) {
    ring[first + 1U].parameter = buffer->bus;
    ring[first + 1U].status = setup->length;
    ring[first + 1U].control = (XHCI_TRB_DATA_STAGE << XHCI_TRB_TYPE_SHIFT) |
        XHCI_TRB_DIR_IN | cycle_bit;
  }

  unsigned int status_index = first + count - 1U;
  ring[status_index].parameter = 0U;
  ring[status_index].status = 0U;
  ring[status_index].control =
      (XHCI_TRB_STATUS_STAGE << XHCI_TRB_TYPE_SHIFT) |
      XHCI_TRB_IOC | (has_data ? 0U : XHCI_TRB_DIR_IN) | cycle_bit;

  uint64_t status_trb = device->ep0.ring.bus +
      (uint64_t)status_index * sizeof(xhci_trb_t);

  result->slot_id = device->slot_id;
  result->status_trb = status_trb;
  if (!xhci_ep0_publish(device, first, count, cache.data_line_size)) {
    if (has_data)
      dma_end_device(buffer);
    device->ep0.failed = true;
    return XHCI_CONTROL_RING_FAILED;
  }

  // Register the status-stage completion before
  // ringing the endpoint doorbell.
  xhci_event_waiter_t *waiter = xhci_waiter_register(
      XHCI_TRB_TRANSFER_EVENT, device->slot_id, 1U, status_trb);
  if (!waiter) {
    if (has_data)
      dma_end_device(buffer);
    device->ep0.failed = true;
    return XHCI_CONTROL_EVENT_FAILED;
  }

  // Associate earlier error-generating TRBs
  // with the same completion owner.
  waiter->td_start = device->ep0.ring.bus +
      (uint64_t)first * sizeof(xhci_trb_t);
  device->ep0.completion.waiter = waiter;

  device->ep0.operation=(xhci_control_ref_t){++last_operation,device->slot_id};
  device->ep0.async=(xhci_control_async_info_t){.state=XHCI_CONTROL_PENDING,
      .result=XHCI_CONTROL_OK,.transfer=*result};
  device->ep0.requested=setup->length;
  device->ep0.operational=controller.capability_length;
  device->ep0.active = true;
  xhci_barrier();

  // Doorbell index is the hardware slot ID.
  // Target 1 selects the default control endpoint.
  xhci_write(controller.doorbell_offset + 4U * device->slot_id, 1U);
  device->ep0.completion.submitted = true;

  device->ep0.started_us=timer_now_us();
  *created=device->ep0.operation;
  return XHCI_CONTROL_OK;
}

xhci_control_result_t xhci_control_start(uint8_t slot_id,
    const xhci_setup_packet_t *setup, xhci_control_ref_t *created,
    xhci_control_info_t *initial) {
  xhci_device_t *device=xhci_device_by_slot(slot_id);
  if (device!=xhci_internal_hub()) device=xhci_downstream_by_slot(slot_id);
  return control_start(device,setup,created,initial);
}

static void control_uncertain(xhci_device_t *device,
    xhci_control_result_t result) {
  device->ep0.async.result=result;
  device->ep0.async.state=XHCI_CONTROL_UNCERTAIN;
  xhci_ep0_mark_uncertain(device);
}

static void control_progress(xhci_device_t *device) {
  xhci_ep0_t *ep=&device->ep0;
  xhci_control_async_info_t *async=&ep->async;
  xhci_control_info_t *r=&async->transfer;
  if (async->state==XHCI_CONTROL_UNCERTAIN) {
    // The dispatcher reconciles the original late owner. No late success
    // copies DMA data, advances the producer or changes the failed result.
    if (ep->completion.completion_seen && !ep->completion.uncertain &&
        !ep->completion.waiter) {
      r->completion_code=ep->completion.completion_code;
      async->state=XHCI_CONTROL_TERMINAL_FAILED;
    }
    return;
  }
  if (async->state!=XHCI_CONTROL_PENDING) return;
  const xhci_controller_status_t *health=xhci_controller_status();
  r->elapsed_us=timer_now_us()-ep->started_us;
  r->controller_status=xhci_read(ep->operational+XHCI_USBSTS);
  xhci_event_waiter_t *waiter=ep->completion.waiter;
  if (!health->running || !health->verified ||
      health->dispatch_fault!=XHCI_DISPATCH_NONE || !waiter || !waiter->active) {
    control_uncertain(device,XHCI_CONTROL_EVENT_FAILED);
    return;
  }
  if (!waiter->completed) {
    if (r->controller_status & (XHCI_STS_HALTED|XHCI_STS_HOST_ERROR))
      control_uncertain(device,XHCI_CONTROL_EVENT_FAILED);
    else if (r->elapsed_us>=XHCI_TRANSFER_TIMEOUT_US)
      control_uncertain(device,XHCI_CONTROL_TIMEOUT);
    return;
  }
  xhci_event_t event=waiter->event;
  ep->completion.waiter=NULL;
  xhci_waiter_release(waiter);
  ep->completion.completion_seen=true;
  ep->completion.completion_code=event.completion_code;
  r->event_type=event.type;r->completion_code=event.completion_code;
  r->endpoint_id=(uint8_t)((event.control>>16)&0x1fU);
  r->event_parameter=event.parameter;r->event_status=event.status;
  ep->active=false;
  async->state=XHCI_CONTROL_TERMINAL_FAILED;
  if (event.completion_code!=XHCI_COMPLETION_SUCCESS) {
    ep->failed=true;async->result=XHCI_CONTROL_TRANSFER_FAILED;
    return;
  }
  if (ep->requested) {
    if (!dma_end_device(&ep->buffer)) {
      ep->failed=true;async->result=XHCI_CONTROL_DMA_FAILED;
      return;
    }
    const uint8_t *bytes=ep->buffer.virtual;
    for (unsigned int i=0;i<ep->requested;i++) r->data[i]=bytes[i];
    r->length=ep->requested;
  }
  cache_info_t cache;
  unsigned int count=ep->requested ? 3U:2U;
  if (!xhci_cache_get_page_geometry(&cache) ||
      !xhci_ep0_advance(device,count,cache.data_line_size)) {
    ep->failed=true;async->result=XHCI_CONTROL_RING_FAILED;
    return;
  }
  async->state=XHCI_CONTROL_COMPLETE;
  async->result=XHCI_CONTROL_OK;
}

static xhci_device_t *control_resolve(xhci_control_ref_t operation) {
  if (!operation.id || !operation.slot_id) return NULL;
  xhci_device_t *device=xhci_device_by_slot(operation.slot_id);
  return device && device->ep0.operation.id==operation.id ? device:NULL;
}
void xhci_control_service(void) {
  for (unsigned int i=0;i<XHCI_MAX_DEVICES;i++) {
    xhci_device_t *device=xhci_device_at(i);
    if (device->ep0.operation.id) control_progress(device);
  }
}
bool xhci_control_poll(xhci_control_ref_t operation,
    xhci_control_async_info_t *info) {
  if (!info) return false;
  *info=(xhci_control_async_info_t){0};
  xhci_device_t *device=control_resolve(operation);
  if (!device) return false;
  control_progress(device);
  *info=device->ep0.async;
  return true;
}
bool xhci_control_reap(xhci_control_ref_t operation,
    xhci_control_async_info_t *info) {
  if (!info) return false;
  *info=(xhci_control_async_info_t){0};
  xhci_device_t *device=control_resolve(operation);
  if (!device || device->ep0.active || device->ep0.completion.waiter ||
      device->ep0.completion.uncertain ||
      (device->ep0.async.state!=XHCI_CONTROL_COMPLETE &&
       device->ep0.async.state!=XHCI_CONTROL_TERMINAL_FAILED)) return false;
  *info=device->ep0.async;
  device->ep0.operation=(xhci_control_ref_t){0};
  device->ep0.async=(xhci_control_async_info_t){0};
  device->ep0.started_us=0;device->ep0.requested=0;device->ep0.operational=0;
  return true;
}

static xhci_control_result_t xhci_control_transfer(xhci_device_t *device,
    const xhci_setup_packet_t *setup, xhci_control_info_t *result) {
  xhci_control_ref_t operation;
  xhci_control_result_t started=control_start(device,setup,&operation,result);
  if (started!=XHCI_CONTROL_OK) return started;
  for (;;) {
    xhci_dispatch_wait_step();
    xhci_control_async_info_t info;
    if (!xhci_control_poll(operation,&info)) return XHCI_CONTROL_EVENT_FAILED;
    if (info.state==XHCI_CONTROL_PENDING) continue;
    *result=info.transfer;
    if (info.state==XHCI_CONTROL_UNCERTAIN) return info.result;
    if (!xhci_control_reap(operation,&info)) return XHCI_CONTROL_EVENT_FAILED;
    *result=info.transfer;
    return info.result;
  }
}

xhci_control_result_t xhci_control_in(
    const xhci_setup_packet_t *setup, xhci_control_info_t *result) {

  if (!setup || !(setup->request_type & 0x80U) ||
      setup->length == 0U)
    return XHCI_CONTROL_NOT_READY;

  return xhci_control_transfer(xhci_internal_hub(), setup, result);
}

xhci_control_result_t xhci_control_no_data(
    const xhci_setup_packet_t *setup, xhci_control_info_t *result) {

  if (!setup || setup->length != 0U)
    return XHCI_CONTROL_NOT_READY;

  return xhci_control_transfer(xhci_internal_hub(), setup, result);
}

xhci_control_result_t xhci_downstream_control_in(uint8_t slot_id,
    const xhci_setup_packet_t *setup, xhci_control_info_t *result) {

  if (!setup || !(setup->request_type & 0x80U) || setup->length == 0U)
    return XHCI_CONTROL_NOT_READY;

  // Only a known downstream slot may issue
  // transfers through its EP0 endpoint.
  xhci_device_t *device = xhci_downstream_by_slot(slot_id);

  if (!device || device->lifecycle.quiesced)
    return XHCI_CONTROL_NOT_READY;

  return xhci_control_transfer(device, setup, result);
}

xhci_control_result_t xhci_downstream_control_no_data(uint8_t slot_id,
    const xhci_setup_packet_t *setup, xhci_control_info_t *result) {

  if (!setup || setup->length != 0U)
    return XHCI_CONTROL_NOT_READY;

  xhci_device_t *device = xhci_downstream_by_slot(slot_id);

  if (!device || device->lifecycle.quiesced)
    return XHCI_CONTROL_NOT_READY;

  return xhci_control_transfer(device, setup, result);
}

bool xhci_downstream_ep0_state(xhci_device_t *device, uint8_t *state) {
  if (!device || !state)
    return false;

  if (!device->addressed || device->slot_id == 0U ||
      device->lifecycle.slot_disabled || device->output.owner != DMA_OWNER_DEVICE ||
      (device->context_size != 32U && device->context_size != 64U))
    return false;

  uint32_t size = device->context_size;
  uint8_t *output = device->output.virtual;
  if (!output)
    return false;

  // The Output Device Context is controller-owned.
  // Read the Slot Context and EP0 Context only.
  if (!cache_invalidate(output, 2U * size))
    return false;

  uint32_t *ep0 = (uint32_t *)(output + size);
  *state = (uint8_t)(ep0[0] & 0x07U);
  return true;
}

static xhci_ep0_recovery_t xhci_ep0_recovery_classify(
    const xhci_ep0_completion_t *owner, bool failed,
    bool active, uint8_t state) {

  if (!owner || !failed || active || !owner->submitted ||
      !owner->completion_seen || owner->completion_code == 0U ||
      owner->uncertain || owner->waiter)
    return XHCI_EP0_RECOVERY_BLOCKED;

  if (owner->completion_code == XHCI_COMPLETION_SUCCESS) {
    // Only an explicitly reconciled late success
    // can recover a timed-out operation this way.
    //
    // Its Status Stage has completed, and no
    // further EP0 TD may have been submitted.
    if (owner->late_completions != 0U && state == XHCI_EP_STATE_RUNNING)
      return XHCI_EP0_RECOVERY_LATE_SUCCESS;

    return XHCI_EP0_RECOVERY_BLOCKED;
  }

  // For an error completion, preserve the existing
  // requirement that EP0 has ceased execution.
  if (state == XHCI_EP_STATE_HALTED || state == XHCI_EP_STATE_ERROR)
    return XHCI_EP0_RECOVERY_HALTED_ERROR;

  return XHCI_EP0_RECOVERY_BLOCKED;
}

#if (ORGOS_DEVELOPMENT)
bool xhci_ep0_recovery_selftest(void) {
  xhci_ep0_completion_t owner = {
    .submitted = true,
    .completion_seen = true,
    .completion_code = XHCI_COMPLETION_SUCCESS,
    .late_completions = 1U
  };

  if (xhci_ep0_recovery_classify(
          &owner, true, false, XHCI_EP_STATE_RUNNING) !=
      XHCI_EP0_RECOVERY_LATE_SUCCESS)
    return false;

  // An ordinary success must not masquerade
  // as a reconciled late completion.
  owner.late_completions = 0U;

  if (xhci_ep0_recovery_classify(
          &owner, true, false, XHCI_EP_STATE_RUNNING) !=
      XHCI_EP0_RECOVERY_BLOCKED)
    return false;

  // An explicit error completion requires a
  // terminal endpoint hardware state.
  owner.completion_code = 6U;

  if (xhci_ep0_recovery_classify(&owner, true, false, XHCI_EP_STATE_HALTED) !=
      XHCI_EP0_RECOVERY_HALTED_ERROR)
    return false;

  if (xhci_ep0_recovery_classify(&owner, true, false, XHCI_EP_STATE_ERROR) !=
      XHCI_EP0_RECOVERY_HALTED_ERROR)
    return false;

  if (xhci_ep0_recovery_classify(
          &owner, true, false, XHCI_EP_STATE_RUNNING) !=
      XHCI_EP0_RECOVERY_BLOCKED)
    return false;

  // Uncertain and incomplete outcomes must
  // never acquire teardown permission.
  owner.uncertain = true;

  if (xhci_ep0_recovery_classify(&owner, true, false, XHCI_EP_STATE_HALTED) !=
      XHCI_EP0_RECOVERY_BLOCKED)
    return false;

  owner.uncertain = false;
  owner.completion_seen = false;

  if (xhci_ep0_recovery_classify(&owner, true, false, XHCI_EP_STATE_HALTED) !=
      XHCI_EP0_RECOVERY_BLOCKED)
    return false;

  return true;
}
#endif

xhci_ep0_recovery_t xhci_downstream_ep0_recovery(uint8_t slot_id) {
  const xhci_controller_status_t *health = xhci_controller_status();
  xhci_device_t *device = xhci_downstream_by_slot(slot_id);
  if (!device || device->slot_id == 0U || !device->addressed ||
      !health->running || !health->verified || health->command_outstanding ||
      health->command_ring_failed || health->dispatch_fault != XHCI_DISPATCH_NONE ||
      device->lifecycle.slot_disabled)
    return XHCI_EP0_RECOVERY_BLOCKED;

  // A completed transfer must have no outstanding
  // EP0 completion owner.
  for (unsigned int i = 0U; i < XHCI_EVENT_WAITERS; i++) {
    const xhci_event_waiter_t *waiter = xhci_completion_at(i);

    if (waiter->active && waiter->slot_id == device->slot_id &&
        waiter->endpoint_id == 1U)
      return XHCI_EP0_RECOVERY_BLOCKED;
  }

  uint8_t state = 0U;

  if (!xhci_downstream_ep0_state(device, &state))
    return XHCI_EP0_RECOVERY_BLOCKED;

  return xhci_ep0_recovery_classify(&device->ep0.completion,
      device->ep0.failed, device->ep0.active, state);
}

