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

static xhci_device_t devices[XHCI_MAX_DEVICES];
#define internal_hub devices[0]
static bool hub_configuration_attempted, hub_configured;
static bool address_attempted, slot_requested;
static uint8_t internal_hub_slot;
static xhci_address_info_t address_info;
typedef enum {
  XHCI_DMA_RELEASE_NOT_READY,
  XHCI_DMA_RELEASE_BUSY,
  XHCI_DMA_RELEASE_READY
} xhci_dma_release_gate_t;


static xhci_device_t *xhci_device_by_connection(
    uint8_t root_port, uint8_t hub_slot, uint8_t hub_port);
static bool xhci_device_context_available(const xhci_device_t *device);
static xhci_device_t *xhci_downstream_context_reserve(uint8_t root_port,
    uint8_t hub_slot, uint8_t hub_port, xhci_slot_result_t *failure);
#if (ORGOS_DEVELOPMENT)
static xhci_route_result_t xhci_route_completion(const xhci_event_t *event,
    xhci_device_t *device, xhci_event_waiter_t *waiters, unsigned int count);
#endif
static bool xhci_stop_verified( xhci_command_result_t result,
    const xhci_command_completion_t *completion,
    const xhci_stop_event_state_t *stop,
    uint8_t slot_id, uint8_t endpoint_id, uint8_t endpoint_state);
static bool xhci_device_alloc_buffers(xhci_device_t *device,
    uint32_t context_size);
static bool xhci_downstream_endpoint_states(
    xhci_device_t *device, uint8_t *in_state, uint8_t *out_state);
static bool xhci_release_buffer(
    dma_buffer_t *buffer, xhci_cleanup_info_t *info);
static bool xhci_disable_commit(xhci_device_t *device,
    xhci_command_result_t result,
    const xhci_command_completion_t *completion);
static xhci_dma_release_gate_t xhci_dma_release_gate(
    const xhci_device_t *device, bool active_waiters);
#if (ORGOS_DEVELOPMENT)
static bool xhci_stop_verification_selftest(void);
#endif
static uint32_t xhci_device_dma_pages(const xhci_device_t *device);

bool xhci_device_diagnostic_owned(const xhci_device_t *device) {
#if ORGOS_DEVELOPMENT
  return device && device->diagnostic_generation != 0U;
#else
  (void)device;
  return false;
#endif
}

xhci_device_t *xhci_device_by_slot(uint8_t slot_id) {
  if (slot_id == 0U)
    return NULL;

  xhci_device_t *found = NULL;
  for (unsigned int i = 0U; i < XHCI_MAX_DEVICES; i++) {
    if (devices[i].slot_id != slot_id)
      continue;
    // Slot identity must be unique. An ambiguous
    // owner must never receive a hardware event.
    if (found != NULL)
      return NULL;
    found = &devices[i];
  }

  return found;
}

xhci_device_t *xhci_downstream_by_slot(uint8_t slot_id) {
  xhci_device_t *device = xhci_device_by_slot(slot_id);

  if (!device || device == &internal_hub ||
      !device->lifecycle.slot_requested || internal_hub.slot_id == 0U ||
      device->root_port != internal_hub.root_port ||
      device->hub_slot != internal_hub.slot_id ||
      device->hub_port == 0U || device->hub_port > USB_HUB_PORTS)
    return NULL;

  return device;
}

static xhci_device_t *xhci_device_by_connection(
    uint8_t root_port, uint8_t hub_slot, uint8_t hub_port) {

  if (root_port == 0U || hub_slot == 0U || hub_port == 0U)
    return NULL;

  xhci_device_t *found = NULL;

  // Entry zero is the permanent internal hub.
  for (unsigned int i = 1U; i < XHCI_MAX_DEVICES; i++) {
    xhci_device_t *device = &devices[i];
    if (!device->lifecycle.slot_requested || device->root_port != root_port ||
        device->hub_slot != hub_slot || device->hub_port != hub_port)
      continue;

    // A connection must never have two software owners.
    if (found)
      return NULL;

    found = device;
  }

  return found;
}

static bool xhci_device_context_available(const xhci_device_t *device) {
  if (!device)
    return false;

  const xhci_device_lifecycle_t *life = &device->lifecycle;

  // Only a completely unused or recycled context
  // may participate in another allocation.
  return !life->slot_requested && !life->address_attempted &&
      !life->ep0_update_attempted && !life->bulk_attempted &&
      !life->disable_attempted && !life->stop_out_attempted &&
      !life->stop_in_attempted && !life->quiesced && !life->slot_disabled &&
      !life->cleaned && device->slot_id == 0U && !device->prepared &&
      !device->addressed && !device->ep0.active && !device->bulk_out.active &&
      !device->bulk_in.receiver.started && device->bulk_in.receiver.waiter == NULL &&
      device->bulk_in.receiver.state == XHCI_BULK_IN_IDLE &&
      device->bulk_in.receiver.queue_count == 0U && device->input.pages == 0U &&
      device->output.pages == 0U && device->ep0.ring.pages == 0U &&
      device->bulk_in.ring.pages == 0U && device->bulk_out.ring.pages == 0U &&
      device->bulk_in.buffer.pages == 0U &&
      device->bulk_out.buffer.pages == 0U &&
      device->ep0.buffer.pages == 0U &&
      device->interrupt.ring.pages == 0U &&
      device->interrupt.buffer.pages == 0U;
}

bool xhci_downstream_connection_ownership(uint8_t root_port, uint8_t hub_slot,
    uint8_t hub_port, xhci_connection_ownership_t *ownership) {

  if (!ownership)
    return false;

  *ownership = XHCI_CONNECTION_UNCERTAIN;

  // This query currently concerns connections
  // beneath the internal four-port USB 2.0 hub.
  if (root_port == 0U || hub_slot == 0U || hub_port == 0U ||
      hub_port > USB_HUB_PORTS)
    return false;

  bool found = false;

  // Entry zero belongs to the internal hub.
  // Inspect only downstream device contexts.
  for (unsigned int i = 1U; i < XHCI_MAX_DEVICES; i++) {
    const xhci_device_t *device = &devices[i];

    // A completely unused or recycled context
    // cannot retain downstream ownership.
    if (xhci_device_context_available(device))
      continue;

    // An occupied context without attributable
    // topology prevents a definite conclusion.
    //
    // This includes unexpected residual state
    // following an incomplete allocation.
    if (device->root_port == 0U || device->hub_slot == 0U ||
        device->hub_port == 0U || device->hub_port > USB_HUB_PORTS)
      return true;

    if (device->root_port != root_port || device->hub_slot != hub_slot ||
        device->hub_port != hub_port)
      continue;

    // Two occupied contexts claiming the same
    // connection constitute ambiguous ownership.
    if (found)
      return true;

    found = true;
  }

  *ownership = found ?  XHCI_CONNECTION_OWNED : XHCI_CONNECTION_UNOWNED;

  return true;
}

static xhci_device_t *xhci_downstream_context_reserve(uint8_t root_port,
    uint8_t hub_slot, uint8_t hub_port, xhci_slot_result_t *failure) {

  if (!failure)
    return NULL;

  *failure = XHCI_SLOT_NOT_READY;

  if (root_port == 0U || hub_slot == 0U || hub_port == 0U)
    return NULL;

  // Use the same ownership assessment as the USB
  // admission and lifecycle layers.
  //
  // An occupied context may retain resources even
  // if it has no confirmed controller slot.
  xhci_connection_ownership_t ownership = XHCI_CONNECTION_UNCERTAIN;
  if (!xhci_downstream_connection_ownership(
      root_port, hub_slot, hub_port, &ownership))
    return NULL;

  // A software context already owns this
  // physical connection. Never submit another
  // Enable Slot command for it.
  if (ownership == XHCI_CONNECTION_OWNED) {
    *failure = XHCI_SLOT_ALREADY_REQUESTED;
    return NULL;
  }

  // An unidentifiable or ambiguous owner prevents
  // further allocation until explicitly resolved.
  if (ownership != XHCI_CONNECTION_UNOWNED)
    return NULL;

  // First-fit allocation is sufficient while all
  // device contexts have identical capabilities.
  for (unsigned int i = 1U; i < XHCI_MAX_DEVICES; i++) {
    xhci_device_t *device = &devices[i];

    if (!xhci_device_context_available(device))
      continue;

    // Reserve topology before the irreversible
    // Enable Slot command is submitted.
    device->root_port = root_port;
    device->hub_slot = hub_slot;
    device->hub_port = hub_port;
    device->lifecycle.slot_requested = true;

    return device;
  }

  // No context can be safely allocated.
  return NULL;
}

xhci_event_waiter_t *xhci_waiter_register(uint8_t type,
    uint8_t slot_id, uint8_t endpoint_id, uint64_t trb_address) {
  if (type == XHCI_TRB_TRANSFER_EVENT && trb_address && endpoint_id &&
      !xhci_device_by_slot(slot_id)) {
    xhci_completion_invalid_registration();
    return NULL;
  }
  return xhci_completion_register(type, slot_id, endpoint_id, trb_address);
}

xhci_route_target_t xhci_completion_target(xhci_device_t *device) {
  return (xhci_route_target_t){
    .slot_id = device->slot_id, .ep0 = &device->ep0.completion,
    .stop_in = &device->bulk_in.stop, .stop_out = &device->bulk_out.stop,
    .in_ring = {.bus=device->bulk_in.ring.bus,
      .pages=device->bulk_in.ring.pages},
    .out_ring = {.bus=device->bulk_out.ring.bus,
      .pages=device->bulk_out.ring.pages}
  };
}

#if (ORGOS_DEVELOPMENT)
static xhci_route_result_t xhci_route_completion(const xhci_event_t *event,
    xhci_device_t *device, xhci_event_waiter_t *waiters, unsigned int count) {
  xhci_route_target_t target = {0};
  if (device) target = xhci_completion_target(device);
  return xhci_completion_route(event, device ? &target : NULL, waiters, count);
}
#endif

static bool xhci_stop_verified( xhci_command_result_t result,
    const xhci_command_completion_t *completion,
    const xhci_stop_event_state_t *stop,
    uint8_t slot_id, uint8_t endpoint_id, uint8_t endpoint_state) {

  if (!completion || !stop || result != XHCI_COMMAND_OK ||
      completion->slot_id != slot_id || stop->armed || !stop->received ||
      stop->slot_id != slot_id || stop->endpoint_id != endpoint_id ||
      stop->trb_address == 0U || !xhci_stopped_code(stop->completion_code))
    return false;

  return endpoint_state == XHCI_EP_STATE_STOPPED;
}

xhci_slot_result_t xhci_enable_slot(xhci_slot_info_t *result) {
  const xhci_controller_status_t *health = xhci_controller_status();
  if (!result)
    return XHCI_SLOT_NOT_READY;

  *result = (xhci_slot_info_t){0};
  result->root_port = 1U;
  result->command_result = XHCI_COMMAND_UNAVAILABLE;

  if (slot_requested)
    return XHCI_SLOT_ALREADY_REQUESTED;

  if (!health->running || !health->verified ||
      health->command_outstanding || health->command_ring_failed)
    return XHCI_SLOT_NOT_READY;

  xhci_port_t port;
  if (!xhci_port_read(1U, &port) || !port.connected || !port.enabled ||
      !port.powered || port.resetting || port.speed != 3U)
    return XHCI_SLOT_NOT_READY;

  xhci_info_t controller;
  if (!xhci_probe(&controller) || controller.max_slots == 0)
    return XHCI_SLOT_NOT_READY;

  // The USB 2.0 Supported Protocol capability reports Slot Type 0.
  // All other Enable Slot command fields are zero.
  xhci_trb_t command = {
    .parameter = 0,
    .status = 0,
    .control = XHCI_TRB_ENABLE_SLOT << XHCI_TRB_TYPE_SHIFT
  };

  // Conservatively reserve this attempt. If completion is lost,
  // another Enable Slot could allocate an additional device slot.
  slot_requested = true;

  xhci_command_completion_t completion;
  xhci_command_result_t status = xhci_command_submit(&command, &completion);
  result->command_result = status;
  result->completion_code = completion.completion_code;
  result->controller_status = completion.controller_status;
  result->slot_id = completion.slot_id;

  if (status != XHCI_COMMAND_OK)
    return XHCI_SLOT_COMMAND_FAILED;

  if (completion.slot_id == 0 || completion.slot_id > controller.max_slots)
    return XHCI_SLOT_INVALID_ID;

  internal_hub_slot = completion.slot_id;
  return XHCI_SLOT_OK;
}

xhci_slot_result_t xhci_enable_downstream_slot(uint8_t hub_port,
    xhci_slot_info_t *result) {
  const xhci_controller_status_t *health = xhci_controller_status();

  if (!result)
    return XHCI_SLOT_NOT_READY;

  *result = (xhci_slot_info_t){0};
  result->root_port = 1U;
  result->command_result = XHCI_COMMAND_UNAVAILABLE;

  // Only direct downstream ports of the internal
  // four-port USB 2.0 hub are currently supported.
  if (hub_port == 0U || hub_port > USB_HUB_PORTS)
    return XHCI_SLOT_NOT_READY;

  if (!internal_hub.prepared || !internal_hub.addressed ||
      internal_hub.slot_id == 0U ||
      !health->running || !health->verified ||
      health->command_outstanding || health->command_ring_failed)
    return XHCI_SLOT_NOT_READY;

  xhci_info_t controller;
  if (!xhci_probe(&controller) || controller.max_slots < 2U)
    return XHCI_SLOT_NOT_READY;

  // Obtain a software context and reserve this
  // connection before requesting a hardware slot.
  xhci_slot_result_t failure = XHCI_SLOT_NOT_READY;
  xhci_device_t *device = xhci_downstream_context_reserve(
      internal_hub.root_port, internal_hub.slot_id, hub_port, &failure);

  if (!device)
    return failure;

  // Enable Slot reserves a controller slot.
  // Topology is programmed later by Address Device.
  xhci_trb_t command = {
    .parameter = 0U,
    .status = 0U,
    .control = XHCI_TRB_ENABLE_SLOT << XHCI_TRB_TYPE_SHIFT
  };

  xhci_command_completion_t completion = {0};
  xhci_command_result_t status = xhci_command_submit(&command, &completion);

  result->command_result = status;
  result->completion_code = completion.completion_code;
  result->controller_status = completion.controller_status;
  result->slot_id = completion.slot_id;

  if (status != XHCI_COMMAND_OK)
    return XHCI_SLOT_COMMAND_FAILED;

  if (completion.slot_id == 0U || completion.slot_id > controller.max_slots)
    return XHCI_SLOT_INVALID_ID;

  // Never associate one controller slot with
  // two software contexts.
  for (unsigned int i = 0U; i < XHCI_MAX_DEVICES; i++) {
    if (&devices[i] != device && devices[i].slot_id == completion.slot_id)
      return XHCI_SLOT_INVALID_ID;
  }

  // The software connection was reserved before
  // submission. Now bind the hardware slot to it.
  device->slot_id = completion.slot_id;

  return XHCI_SLOT_OK;
}

static bool xhci_device_alloc_buffers(xhci_device_t *device,
    uint32_t context_size) {

  if (!device || (context_size != 32U && context_size != 64U))
    return false;

  uint32_t input_size = 34U * context_size;
  uint32_t output_size = 33U * context_size;

  if (!dma_alloc(input_size, 64U, &device->input))
    goto failed;

  if (!dma_alloc(output_size, 64U, &device->output))
    goto failed;

  if (!dma_alloc(PAGE_SIZE, 64U, &device->ep0.ring))
    goto failed;

  // Prepare the transfer-ring Link TRB.
  // The controller will follow this when it reaches
  // the end of the ring.
  xhci_trb_t *ring = device->ep0.ring.virtual;
  xhci_trb_t *link = &ring[XHCI_RING_TRBS - 1U];
  link->parameter = device->ep0.ring.bus;
  link->status = 0U;
  link->control = (XHCI_TRB_LINK << XHCI_TRB_TYPE_SHIFT) |
      XHCI_TRB_TOGGLE_CYCLE | XHCI_TRB_CYCLE;
  device->context_size = (uint8_t)context_size;
  device->ep0.index = 0U;
  device->ep0.cycle = 1U;
  device->ep0.wrap_pending = false;
  device->ep0.failed = false;
  device->ep0.active = false;
  device->ep0.completion = (xhci_ep0_completion_t){0};
  return true;

failed:
  // These allocations have not been handed to the controller.
  if (device->ep0.ring.pages)
    dma_free(&device->ep0.ring);

  if (device->output.pages)
    dma_free(&device->output);

  if (device->input.pages)
    dma_free(&device->input);

  return false;
}

xhci_device_result_t xhci_device_prepare(xhci_device_info_t *result) {
  const xhci_controller_status_t *health = xhci_controller_status();
  if (!result)
    return XHCI_DEVICE_NOT_READY;

  *result = (xhci_device_info_t){0};

  if (internal_hub.prepared)
    return XHCI_DEVICE_ALREADY_PREPARED;

  if (!health->running || !health->verified ||
      internal_hub_slot == 0)
    return XHCI_DEVICE_NOT_READY;

  xhci_info_t controller;
  xhci_port_t port;
  if (!xhci_probe(&controller) ||
      !xhci_port_read(1U, &port) ||
      !port.connected || !port.enabled || !port.powered ||
      port.resetting || port.speed != 3U ||
      internal_hub_slot > controller.max_slots)
    return XHCI_DEVICE_NOT_READY;

  uint32_t hccparams = xhci_read(XHCI_HCCPARAMS1);
  uint32_t context_size =
      (hccparams & XHCI_CONTEXT_SIZE_FLAG) ? 64U : 32U;
  if (!xhci_device_alloc_buffers(&internal_hub, context_size))
    return XHCI_DEVICE_ALLOCATION_FAILED;

  internal_hub.slot_id = internal_hub_slot;
  internal_hub.root_port = 1U;
  internal_hub.hub_slot = 0U;
  internal_hub.hub_port = 0U;
  internal_hub.speed = port.speed;
  internal_hub.ep0.max_packet = XHCI_EP0_MAX_PACKET;
  internal_hub.route_string = 0U;

  // Context offsets are measured in context entries,
  // not necessarily in 32-byte units.
  uint32_t *control = internal_hub.input.virtual;
  uint32_t *slot = (uint32_t *)((uint8_t *)control + context_size);
  uint32_t *ep0 = (uint32_t *)((uint8_t *)slot + context_size);
  // Input Control Context:
  // Add Context flags: A0 (Slot) and A1 (EP0).
  control[1] = 0x00000003U;
  // Slot Context DW0:
  // Context Entries = 1, Speed = High Speed (3).
  slot[0] = (1U << 27) | (3U << 20);
  // Slot Context DW1:
  // Root Hub Port Number = 1.
  slot[1] = 1U << 16;
  // Endpoint 0 Context DW1:
  // Maximum Packet Size = 64.
  // Endpoint Type = 4 (Control).
  // Error Count = 3.
  ep0[1] = (XHCI_EP0_MAX_PACKET << 16) |
      (XHCI_EP0_TYPE_CONTROL << 3) | (3U << 1);
  // Endpoint 0 Context DW2/DW3:
  // Dequeue pointer and initial DCS = 1.
  uint64_t dequeue = internal_hub.ep0.ring.bus | 1ULL;
  ep0[2] = (uint32_t)dequeue;
  ep0[3] = (uint32_t)(dequeue >> 32);
  // Endpoint 0 Context DW4: Average TRB Length.
  // Control endpoints use 8 bytes (xHCI section 6.2.3).
  ep0[4] = 8U;
  // Return inspection values before transferring DMA ownership.
  result->slot_id = internal_hub_slot;
  result->root_port = 1U;
  result->speed = port.speed;
  result->context_size = (uint8_t)context_size;
  result->max_packet_size = XHCI_EP0_MAX_PACKET;
  result->input_context = internal_hub.input.bus;
  result->output_context = internal_hub.output.bus;
  result->ep0_ring = internal_hub.ep0.ring.bus;
  result->input_add_flags = control[1];
  result->slot_dword0 = slot[0];
  result->slot_dword1 = slot[1];
  result->ep0_dword1 = ep0[1];
  result->ep0_dword2 = ep0[2];
  result->ep0_dword3 = ep0[3];

  // The input context and ring will be read by the controller.
  // The output context will be written by the controller.
  if (!dma_begin_device(&internal_hub.input, DMA_TO_DEVICE))
    goto dma_failed;

  if (!dma_begin_device(&internal_hub.output, DMA_BIDIRECTIONAL))
    goto dma_failed;

  if (!dma_begin_device(&internal_hub.ep0.ring, DMA_BIDIRECTIONAL))
    goto dma_failed;

  // DCBAA is already device-owned. Update only the relevant
  // entry, then clean its cache line for PCIe visibility.
  uint64_t *dcbaa = xhci_controller_dcbaa()->virtual;
  dcbaa[internal_hub_slot] = internal_hub.output.bus;

  cache_info_t cache;
  if (!xhci_cache_get_page_geometry(&cache))
    goto published_failed;

  uintptr_t address = (uintptr_t)&dcbaa[internal_hub_slot];
  address &= ~(uintptr_t)(cache.data_line_size - 1U);
  if (!cache_clean((const void *)address, cache.data_line_size))
    goto published_failed;

  xhci_barrier();

  result->dcbaa_entry = dcbaa[internal_hub_slot];
  internal_hub.prepared = true;
  return XHCI_DEVICE_OK;

published_failed:
  // The DCBAA entry may already be visible to the controller.
  // Preserve all DMA allocations for safe diagnosis.
  return XHCI_DEVICE_DMA_FAILED;

dma_failed:
  // Keep handed-off allocations alive. This is conservative;
  // cleanup can be generalised with the device lifecycle.
  return XHCI_DEVICE_DMA_FAILED;
}

xhci_device_result_t xhci_downstream_prepare(
    uint8_t hub_port, uint8_t speed, xhci_device_info_t *result) {
  const xhci_controller_status_t *health = xhci_controller_status();

  if (!result)
    return XHCI_DEVICE_NOT_READY;

  *result = (xhci_device_info_t){0};
  // Locate the context reserved for this physical
  // connection before Enable Slot was submitted.
  xhci_device_t *device = xhci_device_by_connection(
      internal_hub.root_port, internal_hub.slot_id, hub_port);

  if (!device)
    return XHCI_DEVICE_NOT_READY;

  if (device->prepared)
    return XHCI_DEVICE_ALREADY_PREPARED;

  // For now, support the single downstream Full-Speed
  // device attached directly to our four-port hub.
  if (hub_port == 0U || hub_port > USB_HUB_PORTS || speed != 1U ||
      !device->lifecycle.slot_requested || device->slot_id == 0U ||
      device->hub_port != hub_port ||
      device->hub_slot != internal_hub.slot_id ||
      device->root_port != internal_hub.root_port || !internal_hub.prepared ||
      !internal_hub.addressed || !health->running || !health->verified)
    return XHCI_DEVICE_NOT_READY;

  xhci_info_t controller;
  if (!xhci_probe(&controller) ||
      device->slot_id > controller.max_slots ||
      device->slot_id == internal_hub.slot_id)
    return XHCI_DEVICE_NOT_READY;

  uint32_t hccparams = xhci_read(XHCI_HCCPARAMS1);
  uint32_t context_size = (hccparams & XHCI_CONTEXT_SIZE_FLAG) ? 64U : 32U;

  if (!xhci_device_alloc_buffers(device, context_size))
    return XHCI_DEVICE_ALLOCATION_FAILED;

  // Topology was reserved before Enable Slot.
  // Preparation must not change device ownership.
  device->speed = speed;
  device->ep0.max_packet = 8U;
  device->route_string = hub_port;

  // Input Context layout:
  //   Context 0: Input Control Context
  //   Context 1: Slot Context
  //   Context 2: EP0 Context
  uint32_t *control = device->input.virtual;
  uint32_t *slot = (uint32_t *)((uint8_t *)control + context_size);
  uint32_t *ep0 = (uint32_t *)((uint8_t *)slot + context_size);

  // Add Slot Context and EP0 Context.
  control[1] = 0x00000003U;

  // Slot Context DW0:
  //   Context Entries = 1
  //   Speed = 1 (Full Speed)
  //   Route String = downstream port number
  slot[0] = (1U << 27) | ((uint32_t)speed << 20) | device->route_string;

  // Slot Context DW1:
  //   Root Hub Port = same root port as parent hub
  slot[1] = (uint32_t)device->root_port << 16;

  // Slot Context DW2:
  //   TT Hub Slot ID (bits 7:0)
  //   TT Port Number (bits 15:8)
  slot[2] = (uint32_t)device->hub_slot | ((uint32_t)device->hub_port << 8);

  // EP0 Context DW1:
  //   Initial Full-Speed MPS = 8
  //   Endpoint Type = Control (4)
  //   Error Count = 3
  ep0[1] = ((uint32_t)device->ep0.max_packet << 16) |
      (XHCI_EP0_TYPE_CONTROL << 3) | (3U << 1);

  // EP0 transfer-ring dequeue pointer, DCS = 1.
  uint64_t dequeue = device->ep0.ring.bus | 1ULL;
  ep0[2] = (uint32_t)dequeue;
  ep0[3] = (uint32_t)(dequeue >> 32);
  ep0[4] = 8U;

  result->slot_id = device->slot_id;
  result->root_port = device->root_port;
  result->speed = device->speed;
  result->context_size = (uint8_t)context_size;
  result->max_packet_size = device->ep0.max_packet;
  result->input_context = device->input.bus;
  result->output_context = device->output.bus;
  result->ep0_ring = device->ep0.ring.bus;
  result->input_add_flags = control[1];
  result->slot_dword0 = slot[0];
  result->slot_dword1 = slot[1];
  result->slot_dword2 = slot[2];
  result->ep0_dword1 = ep0[1];
  result->ep0_dword2 = ep0[2];
  result->ep0_dword3 = ep0[3];

  // Make contexts and ring available for DMA.
  if (!dma_begin_device(&device->input, DMA_TO_DEVICE))
    return XHCI_DEVICE_DMA_FAILED;

  if (!dma_begin_device(&device->output, DMA_BIDIRECTIONAL))
    return XHCI_DEVICE_DMA_FAILED;

  if (!dma_begin_device(&device->ep0.ring, DMA_BIDIRECTIONAL))
    return XHCI_DEVICE_DMA_FAILED;

  // Publish this device's Output Context in its own
  // DCBAA entry, leaving the upstream hub untouched.
  uint64_t *dcbaa = xhci_controller_dcbaa()->virtual;
  dcbaa[device->slot_id] = device->output.bus;
  cache_info_t cache;
  if (!xhci_cache_get_page_geometry(&cache))
    return XHCI_DEVICE_DMA_FAILED;

  uintptr_t address = (uintptr_t)&dcbaa[device->slot_id];
  address &= ~(uintptr_t)(cache.data_line_size - 1U);
  if (!cache_clean((const void *)address, cache.data_line_size))
    return XHCI_DEVICE_DMA_FAILED;

  xhci_barrier();

  result->dcbaa_entry = dcbaa[device->slot_id];
  device->prepared = true;
  return XHCI_DEVICE_OK;
}

bool xhci_bulk_ring_init(dma_buffer_t *buffer) {
  if (!dma_alloc(PAGE_SIZE, 64U, buffer))
    return false;

  xhci_trb_t *ring = buffer->virtual;
  xhci_trb_t *link = &ring[XHCI_RING_TRBS - 1U];
  link->parameter = buffer->bus;
  link->status = 0U;
  link->control = (XHCI_TRB_LINK << XHCI_TRB_TYPE_SHIFT) |
      XHCI_TRB_TOGGLE_CYCLE | XHCI_TRB_CYCLE;

  return true;
}

xhci_bulk_config_result_t xhci_downstream_bulk_configure(
    uint8_t slot_id, uint8_t in_address, uint16_t in_mps,
    uint8_t out_address, uint16_t out_mps, xhci_bulk_config_info_t *result) {
  const xhci_controller_status_t *health = xhci_controller_status();

  if (!result)
    return XHCI_BULK_CONFIG_NOT_READY;

  *result = (xhci_bulk_config_info_t){0};

  // Only the context owning this downstream slot
  // may configure its transfer endpoints.
  xhci_device_t *device = xhci_downstream_by_slot(slot_id);

  if (!device)
    return XHCI_BULK_CONFIG_NOT_READY;

  // An uncertain Configure Endpoint completion
  // must not permit a second attempt.
  if (device->lifecycle.bulk_attempted)
    return XHCI_BULK_CONFIG_ALREADY_ATTEMPTED;

  if (!device->prepared || !device->addressed ||
      device->slot_id == 0U || !health->running ||
      !health->verified || health->command_outstanding ||
      health->command_ring_failed || device->ep0.active ||
      device->ep0.failed)
    return XHCI_BULK_CONFIG_NOT_READY;

  if (in_address != 0x81U || out_address != 0x02U ||
      in_mps != 64U || out_mps != 64U)
    return XHCI_BULK_CONFIG_INVALID_ENDPOINT;

  if (device->context_size != 32U && device->context_size != 64U)
    return XHCI_BULK_CONFIG_NOT_READY;

  if (device->input.owner != DMA_OWNER_DEVICE ||
      device->output.owner != DMA_OWNER_DEVICE)
    return XHCI_BULK_CONFIG_NOT_READY;

  cache_info_t cache;
  if (!xhci_cache_get_page_geometry(&cache))
    return XHCI_BULK_CONFIG_DMA_FAILED;

  device->lifecycle.bulk_attempted = true;

  if (!xhci_bulk_ring_init(&device->bulk_in.ring))
    return XHCI_BULK_CONFIG_ALLOCATION_FAILED;

  if (!xhci_bulk_ring_init(&device->bulk_out.ring))
    return XHCI_BULK_CONFIG_ALLOCATION_FAILED;

  uint32_t size = device->context_size;
  uint8_t *input = device->input.virtual;
  uint8_t *output = device->output.virtual;
  uint32_t *control = (uint32_t *)input;
  uint32_t *slot = (uint32_t *)(input + size);
  uint32_t *in = (uint32_t *)(input + (XHCI_BULK_IN_DCI + 1U) * size);
  uint32_t *out = (uint32_t *)(input + (XHCI_BULK_OUT_DCI + 1U) * size);

  // Add Slot, EP1 IN and EP2 OUT contexts.
  // Do not change the existing EP0 context.
  control[0] = 0U;
  control[1] = (1U << 0) | (1U << XHCI_BULK_IN_DCI) |
      (1U << XHCI_BULK_OUT_DCI);

  // Context Entries must include the highest DCI.
  slot[0] = (slot[0] & ~(0x1fU << 27)) | (XHCI_BULK_OUT_DCI << 27);

  uint64_t in_dequeue = device->bulk_in.ring.bus | 1ULL;
  uint64_t out_dequeue = device->bulk_out.ring.bus | 1ULL;

  // EP1 IN: type 6, error count 3, MPS 64.
  in[0] = 0U;
  in[1] = ((uint32_t)in_mps << 16) | (XHCI_EP_TYPE_IN << 3) | (3U << 1);
  in[2] = (uint32_t)in_dequeue;
  in[3] = (uint32_t)(in_dequeue >> 32);
  in[4] = in_mps;

  // EP2 OUT: type 2, error count 3, MPS 64.
  out[0] = 0U;
  out[1] = ((uint32_t)out_mps << 16) | (XHCI_EP_TYPE_OUT << 3) | (3U << 1);
  out[2] = (uint32_t)out_dequeue;
  out[3] = (uint32_t)(out_dequeue >> 32);
  out[4] = out_mps;

  result->slot_id = device->slot_id;
  result->in_ring = device->bulk_in.ring.bus;
  result->out_ring = device->bulk_out.ring.bus;
  result->in_context = in[1];
  result->out_context = out[1];

  // Publish the rings before the controller can use them.
  if (!dma_begin_device(&device->bulk_in.ring, DMA_BIDIRECTIONAL))
    return XHCI_BULK_CONFIG_DMA_FAILED;

  if (!dma_begin_device(&device->bulk_out.ring, DMA_BIDIRECTIONAL))
    return XHCI_BULK_CONFIG_DMA_FAILED;

  // The Input Context is already device-owned.
  // Clean all entries up to the highest new DCI.
  if (!cache_clean(input,
      (XHCI_BULK_OUT_DCI + 2U) * size)) return XHCI_BULK_CONFIG_DMA_FAILED;

  xhci_barrier();

  xhci_trb_t command = {
    .parameter = device->input.bus,
    .status = 0U,
    .control = (XHCI_TRB_CONFIGURE_ENDPOINT << XHCI_TRB_TYPE_SHIFT) |
        ((uint32_t)device->slot_id << 24)
  };

  xhci_command_completion_t completion = {0};
  xhci_command_result_t status = xhci_command_submit(&command, &completion);
  result->command_result = status;
  result->completion_code = completion.completion_code;

  if (status != XHCI_COMMAND_OK ||
      completion.slot_id != device->slot_id)
    return XHCI_BULK_CONFIG_COMMAND_FAILED;

  // Inspect the controller-owned Output Context.
  if (!cache_invalidate(output, (XHCI_BULK_OUT_DCI + 1U) * size))
    return XHCI_BULK_CONFIG_DMA_FAILED;

  uint32_t *output_slot = (uint32_t *)output;
  uint32_t *output_in = (uint32_t *)(output + XHCI_BULK_IN_DCI * size);
  uint32_t *output_out = (uint32_t *)(output + XHCI_BULK_OUT_DCI * size);
  result->in_state = (uint8_t)(output_in[0] & 0x07U);
  result->out_state = (uint8_t)(output_out[0] & 0x07U);
  if (((output_slot[0] >> 27) & 0x1fU) != XHCI_BULK_OUT_DCI ||
      result->in_state != 1U || result->out_state != 1U ||
      ((output_in[1] >> 16) & 0xffffU) != in_mps ||
      ((output_out[1] >> 16) & 0xffffU) != out_mps ||
      ((output_in[1] >> 3) & 0x07U) != XHCI_EP_TYPE_IN ||
      ((output_out[1] >> 3) & 0x07U) != XHCI_EP_TYPE_OUT)
    return XHCI_BULK_CONFIG_VERIFY_FAILED;

  device->bulk_out.index = 0U;
  device->bulk_out.cycle = 1U;
  device->bulk_out.active = false;
  device->bulk_out.failed = false;
  device->bulk_out.ready = true;
  device->bulk_in.index = 0U;
  device->bulk_in.cycle = 1U;
  device->bulk_in.wrap_pending = false;
  device->bulk_in.ready = true;
  return XHCI_BULK_CONFIG_OK;
}

#if (ORGOS_DEVELOPMENT)
bool xhci_dma_diag_owned(uint8_t slot_id) {
  xhci_device_t *device = xhci_downstream_by_slot(slot_id);
  return device && device->diagnostic_generation != 0U;
}
#endif

#if (!(ORGOS_DEVELOPMENT))
bool xhci_dma_diag_owned(uint8_t slot_id) { (void)slot_id; return false; }
#endif

xhci_hub_result_t xhci_hub_configure(
    uint8_t ports, uint8_t tt_think_time, xhci_hub_info_t *result) {
  const xhci_controller_status_t *health = xhci_controller_status();

  if (!result)
    return XHCI_HUB_NOT_READY;

  *result = (xhci_hub_info_t){0};
  if (hub_configuration_attempted)
    return hub_configured ?  XHCI_HUB_ALREADY_CONFIGURED : XHCI_HUB_NOT_READY;

  if (!internal_hub.prepared || !internal_hub.addressed ||
      internal_hub.slot_id == 0U ||
      !health->running || !health->verified ||
      health->command_outstanding || health->command_ring_failed ||
      ports == 0U || tt_think_time > 3U)
    return XHCI_HUB_NOT_READY;

  if (internal_hub.input.owner != DMA_OWNER_DEVICE ||
      internal_hub.output.owner != DMA_OWNER_DEVICE)
    return XHCI_HUB_NOT_READY;

  cache_info_t cache;
  if (!xhci_cache_get_page_geometry(&cache))
    return XHCI_HUB_DMA_FAILED;

  uint32_t size = internal_hub.context_size;
  uint8_t *input = internal_hub.input.virtual;
  uint32_t *control = (uint32_t *)input;
  uint32_t *slot = (uint32_t *)(input + size);
  // Configure Endpoint:
  // Drop Context flags = 0.
  // Add Context flags = A0 only (Slot Context).
  // No endpoint contexts are added or removed.
  control[0] = 0U;
  control[1] = 1U;

  // Preserve route, speed and context entries.
  slot[0] |= XHCI_SLOT_HUB_FLAG;

  // Slot DW1: Number of downstream ports, bits 31:24.
  slot[1] = (slot[1] & 0x00ffffffU) | ((uint32_t)ports << 24);

  // Slot DW2: TT Think Time, bits 17:16.
  // MTT remains zero for this single-TT hub.
  slot[2] = (slot[2] & ~0x00030000U) | ((uint32_t)tt_think_time << 16);

  result->slot_id = internal_hub.slot_id;
  result->ports = ports;
  result->tt_think_time = tt_think_time;
  result->slot_dword0 = slot[0];
  result->slot_dword1 = slot[1];
  result->slot_dword2 = slot[2];

  // The input allocation is already device-owned.
  // Publish the modified control and slot contexts.
  if (!cache_clean(input, 2U * size))
    return XHCI_HUB_DMA_FAILED;

  xhci_barrier();

  xhci_trb_t command = {
    .parameter = internal_hub.input.bus,
    .status = 0U,
    .control = (XHCI_TRB_CONFIGURE_ENDPOINT << XHCI_TRB_TYPE_SHIFT) |
        ((uint32_t)internal_hub.slot_id << 24)
  };

  // A completion timeout makes the controller's state
  // uncertain. Never submit this operation twice.
  hub_configuration_attempted = true;
  xhci_command_completion_t completion = {0};
  xhci_command_result_t status = xhci_command_submit(&command, &completion);
  result->command_result = status;
  result->completion_code = completion.completion_code;

  if (status != XHCI_COMMAND_OK || completion.slot_id != internal_hub.slot_id)
    return XHCI_HUB_COMMAND_FAILED;

  // Refresh the first two Output Context entries.
  uint8_t *output = internal_hub.output.virtual;
  if (!cache_invalidate(output, 2U * size))
    return XHCI_HUB_DMA_FAILED;

  uint32_t *output_slot = (uint32_t *)output;
  result->output_dword0 = output_slot[0];
  result->output_dword1 = output_slot[1];
  result->output_dword2 = output_slot[2];
  if (!(output_slot[0] & XHCI_SLOT_HUB_FLAG) ||
      ((output_slot[1] >> 24) & 0xffU) != ports ||
      ((output_slot[2] >> 16) & 3U) != tt_think_time)
    return XHCI_HUB_VERIFY_FAILED;

  hub_configured = true;
  return XHCI_HUB_OK;
}

xhci_address_result_t xhci_address_device( xhci_address_info_t *result) {
  const xhci_controller_status_t *health = xhci_controller_status();
  if (!result)
    return XHCI_ADDRESS_NOT_READY;

  *result = (xhci_address_info_t){0};

  if (address_attempted) {
    if (internal_hub.addressed)
      *result = address_info;
    return XHCI_ADDRESS_ALREADY_ATTEMPTED;
  }

  if (!internal_hub.prepared || internal_hub_slot == 0 ||
      !health->running || !health->verified ||
      health->command_outstanding || health->command_ring_failed)
    return XHCI_ADDRESS_NOT_READY;

  if (internal_hub.input.owner != DMA_OWNER_DEVICE ||
      internal_hub.output.owner != DMA_OWNER_DEVICE ||
      internal_hub.ep0.ring.owner != DMA_OWNER_DEVICE)
    return XHCI_ADDRESS_NOT_READY;

  xhci_port_t port;
  if (!xhci_port_read(1U, &port) || !port.connected || !port.enabled ||
      !port.powered || port.resetting || port.speed != 3U)
    return XHCI_ADDRESS_NOT_READY;

  xhci_info_t controller;
  if (!xhci_probe(&controller) || internal_hub_slot > controller.max_slots)
    return XHCI_ADDRESS_NOT_READY;

  result->slot_id = internal_hub_slot;
  result->command_result = XHCI_COMMAND_UNAVAILABLE;

  // The input context must be 16-byte aligned.
  if ((internal_hub.input.bus & 0x0fULL) != 0)
    return XHCI_ADDRESS_NOT_READY;

  xhci_trb_t command = {
    .parameter = internal_hub.input.bus,
    .status = 0,
    .control = (XHCI_TRB_ADDRESS_DEVICE << XHCI_TRB_TYPE_SHIFT) |
        ((uint32_t)internal_hub_slot << 24)
  };
  // BSR bit 9 is zero: issue USB SET_ADDRESS.
  // Never blindly resubmit if completion is lost.
  address_attempted = true;
  xhci_command_completion_t completion;
  xhci_command_result_t status = xhci_command_submit( &command, &completion);
  result->command_result = status;
  result->completion_code = completion.completion_code;
  result->controller_status = completion.controller_status;
  result->elapsed_us = completion.elapsed_us;

  if (status != XHCI_COMMAND_OK)
    return XHCI_ADDRESS_COMMAND_FAILED;

  if (completion.slot_id != internal_hub_slot)
    return XHCI_ADDRESS_BAD_SLOT;

  // The controller has written the Output Device Context.
  // Invalidate only the relevant cache lines, while keeping
  // the allocation under device ownership.
  cache_info_t cache;
  if (!xhci_cache_get_page_geometry(&cache))
    return XHCI_ADDRESS_VERIFY_FAILED;

  uint32_t size = internal_hub.context_size;
  uint8_t *output = internal_hub.output.virtual;
  if (!cache_invalidate(output, 2U * size))
    return XHCI_ADDRESS_VERIFY_FAILED;

  uint32_t *slot = (uint32_t *)output;
  uint32_t *ep0 = (uint32_t *)(output + size);
  result->slot_dword3 = slot[3];
  result->ep0_dword0 = ep0[0];
  result->usb_address = (uint8_t)(slot[3] & 0xffU);
  result->slot_state = (uint8_t)((slot[3] >> 27) & 0x1fU);
  result->ep0_state = (uint8_t)(ep0[0] & 0x07U);

  // Addressed = 2; endpoint Running = 1.
  if (result->usb_address == 0 || result->usb_address > 127 ||
      result->slot_state != 2U || result->ep0_state != 1U)
    return XHCI_ADDRESS_VERIFY_FAILED;

  internal_hub.addressed = true;
  address_info = *result;
  return XHCI_ADDRESS_OK;
}

xhci_address_result_t xhci_address_downstream(
    uint8_t slot_id, xhci_address_info_t *result) {
  const xhci_controller_status_t *health = xhci_controller_status();

  if (!result)
    return XHCI_ADDRESS_NOT_READY;

  *result = (xhci_address_info_t){0};

  // Address only the context owning this slot.
  // Unknown or ambiguous slot ownership is
  // not permission to issue a hardware command.
  xhci_device_t *device = xhci_downstream_by_slot(slot_id);
  if (!device)
    return XHCI_ADDRESS_NOT_READY;

  // Never repeat Address Device after an uncertain completion.
  if (device->lifecycle.address_attempted)
    return XHCI_ADDRESS_ALREADY_ATTEMPTED;

  // The parent hub must already be registered as a hub
  // in the xHCI Output Slot Context.
  if (!hub_configured || !internal_hub.addressed || !device->prepared ||
      device->addressed || device->slot_id == 0U ||
      device->hub_slot != internal_hub.slot_id || !health->running ||
      !health->verified || health->command_outstanding || health->command_ring_failed)
    return XHCI_ADDRESS_NOT_READY;

  if (device->input.owner != DMA_OWNER_DEVICE ||
      device->output.owner != DMA_OWNER_DEVICE ||
      device->ep0.ring.owner != DMA_OWNER_DEVICE)
    return XHCI_ADDRESS_NOT_READY;

  // Ensure the expected downstream topology is present.
  if (device->root_port != 1U || device->hub_port == 0U ||
      device->hub_port > USB_HUB_PORTS || device->speed != 1U ||
      device->route_string != device->hub_port ||
      device->ep0.max_packet != 8U)
    return XHCI_ADDRESS_NOT_READY;

  xhci_info_t controller;
  if (!xhci_probe(&controller) || device->slot_id > controller.max_slots ||
      device->slot_id == internal_hub.slot_id)
    return XHCI_ADDRESS_NOT_READY;

  // Input Context must be aligned to at least 16 bytes.
  if (device->input.bus & 0x0fULL)
    return XHCI_ADDRESS_NOT_READY;

  if (device->context_size != 32U && device->context_size != 64U)
    return XHCI_ADDRESS_NOT_READY;

  // Check the prepared contexts' essential topology fields before use.
  uint32_t size = device->context_size;
  uint8_t *input = device->input.virtual;
  uint32_t *control = (uint32_t *)input;
  uint32_t *slot = (uint32_t *)(input + size);
  uint32_t *ep0 = (uint32_t *)(input + 2U * size);

  if (control[1] != 3U ||
      (slot[0] & 0x000fffffU) != device->route_string ||
      ((slot[0] >> 20) & 0x0fU) != device->speed ||
      ((slot[1] >> 16) & 0xffU) != device->root_port ||
      (slot[2] & 0xffU) != device->hub_slot ||
      ((slot[2] >> 8) & 0xffU) != device->hub_port ||
      ((ep0[1] >> 16) & 0xffffU) != 8U)
    return XHCI_ADDRESS_NOT_READY;

  result->slot_id = device->slot_id;
  result->command_result = XHCI_COMMAND_UNAVAILABLE;

  // Address Device Command:
  //   Parameter: Input Context bus address
  //   Slot ID:   downstream device slot
  //   BSR = 0:   controller performs SET_ADDRESS
  xhci_trb_t command = {
    .parameter = device->input.bus,
    .status = 0U,
    .control = (XHCI_TRB_ADDRESS_DEVICE << XHCI_TRB_TYPE_SHIFT) |
        ((uint32_t)device->slot_id << 24)
  };

  device->lifecycle.address_attempted = true;
  xhci_command_completion_t completion = {0};
  xhci_command_result_t status = xhci_command_submit(&command, &completion);
  result->command_result = status;
  result->completion_code = completion.completion_code;
  result->controller_status = completion.controller_status;
  result->elapsed_us = completion.elapsed_us;

  if (status != XHCI_COMMAND_OK)
    return XHCI_ADDRESS_COMMAND_FAILED;

  if (completion.slot_id != device->slot_id)
    return XHCI_ADDRESS_BAD_SLOT;

  // Refresh the Output Slot and EP0 contexts.
  // DMA ownership remains with the controller.
  cache_info_t cache;
  if (!xhci_cache_get_page_geometry(&cache))
    return XHCI_ADDRESS_VERIFY_FAILED;

  uint8_t *output = device->output.virtual;
  if (!cache_invalidate(output, 2U * size))
    return XHCI_ADDRESS_VERIFY_FAILED;

  uint32_t *output_slot = (uint32_t *)output;
  uint32_t *output_ep0 = (uint32_t *)(output + size);
  result->slot_dword3 = output_slot[3];
  result->ep0_dword0 = output_ep0[0];
  result->usb_address = (uint8_t)(output_slot[3] & 0xffU);
  result->slot_state = (uint8_t)((output_slot[3] >> 27) & 0x1fU);
  result->ep0_state = (uint8_t)(output_ep0[0] & 0x07U);
  // A successful Address Device command should leave
  // the slot Addressed and Endpoint 0 Running.
  if (result->usb_address == 0U || result->usb_address > 127U ||
      result->slot_state != 2U || result->ep0_state != 1U)
    return XHCI_ADDRESS_VERIFY_FAILED;

  device->addressed = true;
  return XHCI_ADDRESS_OK;
}

xhci_ep0_update_result_t xhci_downstream_ep0_update(uint8_t slot_id,
    uint16_t max_packet_size, xhci_ep0_update_info_t *result) {
  const xhci_controller_status_t *health = xhci_controller_status();

  if (!result)
    return XHCI_EP0_UPDATE_NOT_READY;

  *result = (xhci_ep0_update_info_t){0};

  xhci_device_t *device = xhci_downstream_by_slot(slot_id);
  if (!device)
    return XHCI_EP0_UPDATE_NOT_READY;

  if (device->lifecycle.ep0_update_attempted)
    return XHCI_EP0_UPDATE_ALREADY_ATTEMPTED;

  if (!device->prepared || !device->addressed || device->slot_id == 0U ||
      !health->running || !health->verified || health->command_outstanding ||
      health->command_ring_failed || device->ep0.active ||
      device->ep0.failed || max_packet_size != 64U)
    return XHCI_EP0_UPDATE_NOT_READY;

  if (device->input.owner != DMA_OWNER_DEVICE ||
      device->output.owner != DMA_OWNER_DEVICE ||
      device->ep0.ring.owner != DMA_OWNER_DEVICE)
    return XHCI_EP0_UPDATE_NOT_READY;

  if (device->context_size != 32U && device->context_size != 64U)
    return XHCI_EP0_UPDATE_NOT_READY;

  cache_info_t cache;
  if (!xhci_cache_get_page_geometry(&cache))
    return XHCI_EP0_UPDATE_DMA_FAILED;

  uint32_t size = device->context_size;
  uint8_t *input = device->input.virtual;
  uint8_t *output = device->output.virtual;
  // Output Context layout:
  //   Context 0: Slot
  //   Context 1: EP0
  // Input Context layout:
  //   Context 0: Input Control
  //   Context 1: Slot
  //   Context 2: EP0
  if (!cache_invalidate(output, 2U * size))
    return XHCI_EP0_UPDATE_DMA_FAILED;

  uint32_t *output_ep0 = (uint32_t *)(output + size);
  uint32_t *input_ep0 = (uint32_t *)(input + 2U * size);
  uint32_t *control = (uint32_t *)input;
  // Copy the controller's current EP0 Context.
  for (uint32_t i = 0U; i < size / sizeof(uint32_t); i++)
    input_ep0[i] = output_ep0[i];

  result->slot_id = device->slot_id;
  result->old_mps = (uint16_t)(output_ep0[1] >> 16);
  if (result->old_mps != 8U || (output_ep0[0] & 0x07U) != 1U)
    return XHCI_EP0_UPDATE_NOT_READY;

  // Evaluate Context:
  //   Drop flags = 0
  //   Add flags = A1 (EP0) only
  control[0] = 0U;
  control[1] = 2U;

  // Change only Max Packet Size, bits 31:16 of EP0 DW1.
  input_ep0[1] = (input_ep0[1] & 0x0000ffffU) |
      ((uint32_t)max_packet_size << 16);

  result->input_dword1 = input_ep0[1];
  result->new_mps = max_packet_size;

  // Publish the Input Control Context and Input EP0
  // Context. Include the intervening Slot Context.
  if (!cache_clean(input, 3U * size))
    return XHCI_EP0_UPDATE_DMA_FAILED;

  xhci_barrier();

  xhci_trb_t command = {
    .parameter = device->input.bus,
    .status = 0U,
    .control = (XHCI_TRB_EVALUATE_CONTEXT << XHCI_TRB_TYPE_SHIFT) |
        ((uint32_t)device->slot_id << 24)
  };

  // An uncertain command completion must not be retried.
  device->lifecycle.ep0_update_attempted = true;
  xhci_command_completion_t completion = {0};
  xhci_command_result_t status = xhci_command_submit(&command, &completion);
  result->command_result = status;
  result->completion_code = completion.completion_code;
  result->elapsed_us = completion.elapsed_us;

  if (status != XHCI_COMMAND_OK || completion.slot_id != device->slot_id)
    return XHCI_EP0_UPDATE_COMMAND_FAILED;

  // Inspect the controller's updated EP0 Context.
  if (!cache_invalidate(output, 2U * size))
    return XHCI_EP0_UPDATE_DMA_FAILED;

  result->output_dword1 = output_ep0[1];
  result->ep0_state = (uint8_t)(output_ep0[0] & 0x07U);
  if ((output_ep0[1] >> 16) != max_packet_size || result->ep0_state != 1U)
    return XHCI_EP0_UPDATE_VERIFY_FAILED;

  device->ep0.max_packet = max_packet_size;
  return XHCI_EP0_UPDATE_OK;
}

bool xhci_downstream_quiesce(uint8_t slot_id) {
  xhci_device_t *device = xhci_downstream_by_slot(slot_id);

  if (!device)
    return false;

  // Quiescing is idempotent. Once set, the
  // device must not accept new transfers.
  device->lifecycle.quiesced = true;
  return true;
}

bool xhci_downstream_is_quiesced(uint8_t slot_id) {
  xhci_device_t *device = xhci_downstream_by_slot(slot_id);

  if (!device)
    return false;

  return device->lifecycle.quiesced;
}

bool xhci_downstream_is_slot_disabled(uint8_t slot_id) {
  xhci_device_t *device = xhci_downstream_by_slot(slot_id);

  return device && device->lifecycle.slot_disabled;
}

static bool xhci_downstream_endpoint_states(
    xhci_device_t *device, uint8_t *in_state, uint8_t *out_state) {

  if (!device || !in_state || !out_state)
    return false;

  if (!device->addressed || device->slot_id == 0U ||
      device->lifecycle.slot_disabled || device->output.owner != DMA_OWNER_DEVICE ||
      (device->context_size != 32U && device->context_size != 64U))
    return false;

  // The Output Device Context belongs to the controller.
  // Invalidate its cache lines before inspecting it.
  uint32_t size = device->context_size;
  uint8_t *output = device->output.virtual;

  if (!output)
    return false;

  if (!cache_invalidate(output, (XHCI_BULK_OUT_DCI + 1U) * size))
    return false;

  uint32_t *in = (uint32_t *)(output + XHCI_BULK_IN_DCI * size);
  uint32_t *out = (uint32_t *)(output + XHCI_BULK_OUT_DCI * size);
  *in_state = (uint8_t)(in[0] & 0x07U);
  *out_state = (uint8_t)(out[0] & 0x07U);

  return true;
}

bool xhci_downstream_transfer_state(
    uint8_t slot_id, xhci_downstream_transfer_state_t *state) {

  if (!state)
    return false;

  *state = (xhci_downstream_transfer_state_t){0};

  xhci_device_t *device = xhci_downstream_by_slot(slot_id);
  if (!device)
    return false;

  state->slot_id = device->slot_id;
  state->quiesced = device->lifecycle.quiesced;
  state->ep0_active = device->ep0.active;
  state->ep0_failed = device->ep0.failed;
  state->ep0_submitted = device->ep0.completion.submitted;
  state->ep0_completion_seen = device->ep0.completion.completion_seen;
  state->ep0_completion_code = device->ep0.completion.completion_code;
  state->ep0_uncertain = device->ep0.completion.uncertain;
  state->ep0_late_completions = device->ep0.completion.late_completions;
  state->ep0_state_valid =
      xhci_downstream_ep0_state(device, &state->ep0_state);
  state->bulk_out_active = device->bulk_out.active;
  state->bulk_out_waiter_pending = xhci_bulk_out_owner_pending(device);
  state->bulk_in_started = device->bulk_in.receiver.started;
  state->bulk_in_pending = device->bulk_in.receiver.state == XHCI_BULK_IN_PENDING;
  state->bulk_in_completed = device->bulk_in.receiver.waiter &&
      device->bulk_in.receiver.waiter->completed;
  state->bulk_in_failed = device->bulk_in.receiver.state == XHCI_BULK_IN_FAILED;
  state->bulk_in_completion_code = device->bulk_in.receiver.info.completion_code;
  state->endpoint_states_valid = xhci_downstream_endpoint_states(
          device, &state->bulk_in_ep_state, &state->bulk_out_ep_state);

  for (unsigned int i = 0U; i < XHCI_EVENT_WAITERS; i++) {
    const xhci_event_waiter_t *waiter = xhci_completion_at(i);
    if (waiter->active && waiter->slot_id == device->slot_id)
      state->active_waiters++;
  }

  return true;
}

static bool xhci_release_buffer(
    dma_buffer_t *buffer, xhci_cleanup_info_t *info) {

  if (!buffer->pages)
    return true;

  // Disable Slot has completed.
  // The controller no longer uses
  // this device's allocations.
  if (buffer->owner == DMA_OWNER_DEVICE && !dma_end_device(buffer))
    return false;

  unsigned int pages = buffer->pages;

  if (!dma_free(buffer))
    return false;

  info->buffers_released++;
  info->pages_released += pages;

  return true;
}

static bool xhci_disable_commit(xhci_device_t *device,
    xhci_command_result_t result,
    const xhci_command_completion_t *completion) {

  if (!device || !completion || !device->lifecycle.disable_attempted ||
      !device->lifecycle.quiesced ||
      device->lifecycle.slot_disabled || device->slot_id == 0U ||
      result != XHCI_COMMAND_OK || completion->slot_id != device->slot_id ||
      completion->completion_code != XHCI_COMPLETION_SUCCESS)
    return false;

  // This is the only transition which grants
  // permission to reclaim device-owned DMA.
  //
  // No speculative inference from a timeout or
  // controller state is permitted.
  device->lifecycle.slot_disabled = true;

  return true;
}

static xhci_dma_release_gate_t xhci_dma_release_gate(
    const xhci_device_t *device, bool active_waiters) {

  if (!device)
    return XHCI_DMA_RELEASE_NOT_READY;

  // Disable Slot must have been attempted and
  // definitively confirmed for this exact slot.
  if (!device->lifecycle.quiesced || !device->lifecycle.disable_attempted ||
      !device->lifecycle.slot_disabled || device->slot_id == 0U ||
      device->ep0.active ||
      device->ep0.completion.uncertain || device->ep0.completion.waiter ||
      (device->ep0.completion.submitted &&
       !device->ep0.completion.completion_seen) ||
      device->bulk_out.active || device->bulk_out.waiter ||
      device->bulk_out.async.state == XHCI_BULK_OUT_ASYNC_PENDING ||
      device->bulk_out.async.state == XHCI_BULK_OUT_ASYNC_UNCERTAIN)
    return XHCI_DMA_RELEASE_NOT_READY;

  // An active receive stream must be retired
  // after Disable Slot, before its DMA is freed.
  if (device->bulk_in.receiver.started || device->bulk_in.receiver.waiter ||
      device->bulk_in.receiver.state == XHCI_BULK_IN_PENDING)
    return XHCI_DMA_RELEASE_BUSY;

  // No old completion owner may survive cleanup.
  if (active_waiters)
    return XHCI_DMA_RELEASE_BUSY;

  return XHCI_DMA_RELEASE_READY;
}

#if (ORGOS_DEVELOPMENT)
bool xhci_disable_fault_selftest(void) {
  // No real device, DMA allocation or controller
  // state is modified by this test.
  static xhci_device_t sample;

  xhci_event_waiter_t waiters[2] = {0};

  const struct {
    xhci_command_result_t result;
    uint8_t slot;
    uint8_t code;
    bool accepted;
  } cases[] = {
    {XHCI_COMMAND_TIMEOUT, 2U, 0U, false},
    {XHCI_COMMAND_FAILED, 2U, 6U, false},
    {XHCI_COMMAND_OK, 3U, XHCI_COMPLETION_SUCCESS, false},
    {XHCI_COMMAND_OK, 2U, 6U, false},
    {XHCI_COMMAND_OK, 2U, XHCI_COMPLETION_SUCCESS, true}
  };

  for (unsigned int i = 0U; i < sizeof(cases) / sizeof(cases[0]); i++) {

    // Each scenario represents an independent
    // device incarnation. No failed command
    // is retried within the same incarnation.
    sample = (xhci_device_t){0};
    sample.slot_id = 2U;
    sample.lifecycle.quiesced = true;
    sample.lifecycle.disable_attempted = true;

    sample.bulk_out.buffer.owner = DMA_OWNER_DEVICE;
    sample.bulk_out.buffer.pages = 1U;

    xhci_command_completion_t completion = {
      .slot_id = cases[i].slot,
      .completion_code = cases[i].code
    };

    bool accepted = xhci_disable_commit(
        &sample, cases[i].result, &completion);

    if (accepted != cases[i].accepted ||
        sample.lifecycle.slot_disabled != accepted ||
        !sample.lifecycle.disable_attempted)
      return false;

    xhci_dma_release_gate_t gate = xhci_dma_release_gate(&sample,
          xhci_completion_waiters_busy(waiters, 2U, sample.slot_id));

    if (gate != (accepted ?  XHCI_DMA_RELEASE_READY :
            XHCI_DMA_RELEASE_NOT_READY))
      return false;

    // Rejected completions cannot reclaim DMA.
    if (sample.bulk_out.buffer.owner != DMA_OWNER_DEVICE ||
        sample.bulk_out.buffer.pages != 1U)
      return false;
  }

  // The final scenario was a confirmed success.
  // Its slot may not be disabled a second time.
  xhci_command_completion_t completion = {
    .slot_id = 2U,
    .completion_code = XHCI_COMPLETION_SUCCESS
  };

  if (xhci_disable_commit(&sample, XHCI_COMMAND_OK, &completion))
    return false;

  // An unresolved EP0 overrides an otherwise
  // confirmed Disable Slot operation.
  sample.ep0.completion.uncertain = true;
  if (xhci_dma_release_gate(&sample,
          xhci_completion_waiters_busy(waiters, 2U, sample.slot_id)) !=
      XHCI_DMA_RELEASE_NOT_READY)
    return false;

  sample.ep0.completion.uncertain = false;

  // Inconsistent outstanding Bulk OUT ownership
  // must also prevent reclamation.
  sample.bulk_out.async.state = XHCI_BULK_OUT_ASYNC_UNCERTAIN;
  if (xhci_dma_release_gate(&sample,
          xhci_completion_waiters_busy(waiters, 2U, sample.slot_id)) != XHCI_DMA_RELEASE_NOT_READY)
    return false;

  // A definitively cancelled transfer may be
  // cleaned up once its slot is disabled.
  sample.bulk_out.async.state = XHCI_BULK_OUT_ASYNC_FAILED;
  if (xhci_dma_release_gate(&sample,
          xhci_completion_waiters_busy(waiters, 2U, sample.slot_id)) != XHCI_DMA_RELEASE_READY)
    return false;

  // An old Bulk IN stream still needs retirement.
  sample.bulk_in.receiver.started = true;
  if (xhci_dma_release_gate(&sample,
          xhci_completion_waiters_busy(waiters, 2U, sample.slot_id)) != XHCI_DMA_RELEASE_BUSY)
    return false;

  sample.bulk_in.receiver.started = false;

  // A waiter belonging to another slot is not
  // grounds for rejecting this device's cleanup.
  waiters[0] = (xhci_event_waiter_t){
    .active = true,
    .slot_id = 3U,
    .type = XHCI_TRB_TRANSFER_EVENT
  };
  if (xhci_dma_release_gate(&sample,
          xhci_completion_waiters_busy(waiters, 2U, sample.slot_id)) != XHCI_DMA_RELEASE_READY)
    return false;

  // But a waiter belonging to the original
  // hardware slot must prohibit reclamation.
  waiters[0].slot_id = 2U;
  if (xhci_dma_release_gate(&sample,
          xhci_completion_waiters_busy(waiters, 2U, sample.slot_id)) != XHCI_DMA_RELEASE_BUSY)
    return false;

  // A cleared waiter restores eligibility.
  waiters[0].active = false;
  if (xhci_dma_release_gate(&sample,
          xhci_completion_waiters_busy(waiters, 2U, sample.slot_id)) != XHCI_DMA_RELEASE_READY)
    return false;

  // None of these decisions may have modified
  // the synthetic DMA allocation or its owner.
  return sample.bulk_out.buffer.pages == 1U &&
      sample.bulk_out.buffer.owner == DMA_OWNER_DEVICE;
}
#endif

bool xhci_downstream_is_cleaned(uint8_t slot_id) {
  xhci_device_t *device = xhci_downstream_by_slot(slot_id);

  return device && device->lifecycle.cleaned;
}

xhci_cleanup_result_t xhci_downstream_cleanup(
    uint8_t slot_id, xhci_cleanup_info_t *info) {
  const xhci_controller_status_t *health = xhci_controller_status();

  if (!info)
    return XHCI_CLEANUP_NOT_READY;

  *info = (xhci_cleanup_info_t){0};

  // DMA resources may only be released by the
  // context owning this confirmed hardware slot.
  xhci_device_t *device = xhci_downstream_by_slot(slot_id);

  if (!device)
    return XHCI_CLEANUP_NOT_READY;

  if (device->lifecycle.cleaned)
    return XHCI_CLEANUP_ALREADY_DONE;

  if (!health->running || !health->verified ||
      health->command_outstanding || health->command_ring_failed)
    return XHCI_CLEANUP_NOT_READY;

  xhci_dma_release_gate_t gate = xhci_dma_release_gate(
      device, xhci_completion_slot_busy(device->slot_id));

  if (gate == XHCI_DMA_RELEASE_NOT_READY)
    return XHCI_CLEANUP_NOT_READY;

  if (gate == XHCI_DMA_RELEASE_BUSY)
    return XHCI_CLEANUP_BUSY;

  info->slot_id = device->slot_id;

#if ORGOS_DEVELOPMENT
  xhci_dma_diag_service();
#endif

  // Keep the DMA descriptors intact until each allocation is released.
  if (!xhci_release_buffer(&device->bulk_in.buffer, info))
    return XHCI_CLEANUP_DMA_FAILED;
#if ORGOS_DEVELOPMENT
  xhci_dma_diag_released(device->diagnostic_generation, true);
#endif

  if (!xhci_release_buffer(&device->bulk_out.buffer, info))
    return XHCI_CLEANUP_DMA_FAILED;
#if ORGOS_DEVELOPMENT
  xhci_dma_diag_released(device->diagnostic_generation, false);
#endif

  if (!xhci_release_buffer(&device->ep0.buffer, info))
    return XHCI_CLEANUP_DMA_FAILED;

  if (!xhci_release_buffer(&device->bulk_in.ring, info))
    return XHCI_CLEANUP_DMA_FAILED;

  if (!xhci_release_buffer(&device->bulk_out.ring, info))
    return XHCI_CLEANUP_DMA_FAILED;

  if (!xhci_release_buffer(&device->ep0.ring, info))
    return XHCI_CLEANUP_DMA_FAILED;

  if (!xhci_release_buffer(&device->input, info))
    return XHCI_CLEANUP_DMA_FAILED;

  if (!xhci_release_buffer(&device->output, info))
    return XHCI_CLEANUP_DMA_FAILED;

  // Leave the old slot identity intact
  // until software teardown completes.
  device->bulk_in.ready = false;
  device->bulk_out.ready = false;
  device->prepared = false;
  device->addressed = false;
  device->lifecycle.cleaned = true;

  return XHCI_CLEANUP_OK;
}

#if (ORGOS_DEVELOPMENT)
static bool xhci_stop_verification_selftest(void) {
  xhci_command_completion_t completion = {
    .slot_id = 2U
  };

  xhci_stop_event_state_t stop = {
    .received = true,
    .slot_id = 2U,
    .endpoint_id = XHCI_BULK_OUT_DCI,
    .completion_code = XHCI_COMPLETION_STOPPED,
    .trb_address = 0x1000ULL
  };

  if (!xhci_stop_verified(XHCI_COMMAND_OK, &completion, &stop, 2U,
      XHCI_BULK_OUT_DCI, XHCI_EP_STATE_STOPPED))
    return false;

  // Failed command: a stopped event is not enough.
  if (xhci_stop_verified(XHCI_COMMAND_TIMEOUT, &completion, &stop, 2U,
      XHCI_BULK_OUT_DCI, XHCI_EP_STATE_STOPPED))
    return false;

  // Successful command for another hardware slot.
  completion.slot_id = 3U;

  if (xhci_stop_verified(XHCI_COMMAND_OK, &completion, &stop, 2U,
      XHCI_BULK_OUT_DCI, XHCI_EP_STATE_STOPPED))
    return false;

  completion.slot_id = 2U;

  // Missing stopped event.
  stop.received = false;

  if (xhci_stop_verified(XHCI_COMMAND_OK, &completion, &stop, 2U,
      XHCI_BULK_OUT_DCI, XHCI_EP_STATE_STOPPED))
    return false;

  stop.received = true;

  // Incorrect endpoint ownership.
  stop.endpoint_id = XHCI_BULK_IN_DCI;

  if (xhci_stop_verified(XHCI_COMMAND_OK, &completion, &stop, 2U,
      XHCI_BULK_OUT_DCI, XHCI_EP_STATE_STOPPED))
    return false;

  stop.endpoint_id = XHCI_BULK_OUT_DCI;

  // An ordinary success event is not a stopped event.
  stop.completion_code = XHCI_COMPLETION_SUCCESS;

  if (xhci_stop_verified(XHCI_COMMAND_OK, &completion, &stop, 2U,
      XHCI_BULK_OUT_DCI, XHCI_EP_STATE_STOPPED))
    return false;

  stop.completion_code = XHCI_COMPLETION_STOPPED;

  // Event received, but endpoint still Running.
  if (xhci_stop_verified(XHCI_COMMAND_OK, &completion, &stop, 2U,
      XHCI_BULK_OUT_DCI, XHCI_EP_STATE_RUNNING))
    return false;

  // All three recognised stopped completion codes.
  for (uint8_t code = XHCI_COMPLETION_STOPPED;
      code <= XHCI_COMPLETION_STOPPED_SHORT_PACKET; code++) {

    stop.completion_code = code;

    if (!xhci_stop_verified(XHCI_COMMAND_OK, &completion, &stop, 2U,
        XHCI_BULK_OUT_DCI, XHCI_EP_STATE_STOPPED))
      return false;
  }

  return true;
}
#endif

#if (ORGOS_DEVELOPMENT)
bool xhci_cancellation_fault_selftest(void) {
  if (!xhci_stop_verification_selftest())
    return false;

  // The sample must not occupy the small kernel
  // stack. No real controller context is modified.
  static xhci_device_t sample;

  for (unsigned int scenario = 0U; scenario < 3U; scenario++) {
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
      .state = scenario == 2U ?
          XHCI_BULK_OUT_ASYNC_UNCERTAIN : XHCI_BULK_OUT_ASYNC_PENDING,
      .result = scenario == 2U ? XHCI_BULK_OUT_TIMEOUT : XHCI_BULK_OUT_OK,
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
      .completion_code = XHCI_COMPLETION_STOPPED,
      .trb_address = 0x1010ULL
    };

    // Scenario 1: the original transfer completes
    // normally while Stop Endpoint is in progress.
    if (scenario == 1U) {
      waiter.completed = true;
      waiter.event = (xhci_event_t){
        .type = XHCI_TRB_TRANSFER_EVENT,
        .slot_id = 2U,
        .completion_code = XHCI_COMPLETION_SUCCESS,
        .parameter = 0x1000ULL,
        .status = 0x1234U
      };

      // A misattributed completion must not
      // authorise retiring the original waiter.
      waiter.event.slot_id = 3U;

      if (xhci_bulk_out_stop_reconcile(&sample, &stop, true))
        return false;

      if (!waiter.active || !sample.bulk_out.active)
        return false;

      waiter.event.slot_id = 2U;
    }

    // Scenario 0: the transfer never completed.
    // Scenario 2: it timed out before disconnection.
    // In either case, failed verification must
    // retain the original completion owner.
    if (xhci_bulk_out_stop_reconcile(&sample, &stop, false))
      return false;

    if (!sample.bulk_out.active || sample.bulk_out.waiter != &waiter ||
        !waiter.active || sample.bulk_out.buffer.owner != DMA_OWNER_DEVICE)
      return false;

    // Corrupt the waiter's claimed TRB address.
    waiter.trb_address = 0x2000ULL;

    if (xhci_bulk_out_stop_reconcile(&sample, &stop, true))
      return false;

    if (!waiter.active || !sample.bulk_out.active)
      return false;

    waiter.trb_address = 0x1000ULL;

    // Now supply a verified stop for the original
    // hardware slot and endpoint.
    if (!xhci_bulk_out_stop_reconcile(&sample, &stop, true))
      return false;

    if (sample.bulk_out.active || !sample.bulk_out.failed ||
        sample.bulk_out.waiter || waiter.active ||
        sample.bulk_out.async.state != XHCI_BULK_OUT_ASYNC_FAILED ||
        sample.bulk_out.async.result != XHCI_BULK_OUT_CANCELLED ||
        sample.bulk_out.buffer.owner != DMA_OWNER_DEVICE)
      return false;

    // If the transfer completed before the stop,
    // its actual completion evidence is preserved.
    if (scenario == 1U) {
      if (sample.bulk_out.async.transfer.completion_code !=
              XHCI_COMPLETION_SUCCESS ||
          sample.bulk_out.async.transfer.event_parameter != 0x1000ULL ||
          sample.bulk_out.async.transfer.event_status != 0x1234U)
        return false;
    } else {
      if (sample.bulk_out.async.transfer.completion_code !=
              XHCI_COMPLETION_STOPPED ||
          sample.bulk_out.async.transfer.event_parameter != 0x1010ULL)
        return false;
    }

    // An already reconciled owner cannot be
    // released for a second time.
    if (xhci_bulk_out_stop_reconcile(&sample, &stop, true))
      return false;
  }

  return true;
}
#endif

#if (ORGOS_DEVELOPMENT)
bool xhci_route_fault_selftest(void) {
  // Synthetic records only. No device-table entry,
  // live waiter or hardware ring is modified.
  static xhci_device_t sample;

  sample = (xhci_device_t){0};
  sample.slot_id = 2U;

  xhci_event_waiter_t waiter = {
    .active = true,
    .type = XHCI_TRB_TRANSFER_EVENT,
    .slot_id = 2U,
    .endpoint_id = XHCI_BULK_OUT_DCI,
    .trb_address = 0x1000ULL
  };

  xhci_event_t event = {
    .type = XHCI_TRB_TRANSFER_EVENT,
    .slot_id = 3U,
    .parameter = 0x1000ULL,
    .control = (uint32_t)XHCI_BULK_OUT_DCI << 16,
    .completion_code = XHCI_COMPLETION_SUCCESS
  };

  // An event for another slot has no claim on
  // this transfer, even with the same TRB address.
  if (xhci_route_completion(&event, NULL, &waiter, 1U) !=
      XHCI_ROUTE_UNMATCHED || waiter.completed)
    return false;

  // The correct slot but wrong endpoint is
  // equally insufficient.
  event.slot_id = 2U;
  event.control = (uint32_t)XHCI_BULK_IN_DCI << 16;

  if (xhci_route_completion(&event, &sample, &waiter, 1U) !=
      XHCI_ROUTE_UNMATCHED || waiter.completed)
    return false;

  event.control = (uint32_t)XHCI_BULK_OUT_DCI << 16;

  if (xhci_route_completion(&event, &sample, &waiter, 1U) !=
      XHCI_ROUTE_MATCHED || !waiter.completed)
    return false;

  // Duplicate delivery must be detected rather
  // than silently consuming the same event twice.
  if (xhci_route_completion(&event, &sample, &waiter, 1U) !=
      XHCI_ROUTE_DUPLICATE)
    return false;

  // Simulate a fresh pending transfer.
  waiter.completed = false;
  waiter.event = (xhci_event_t){0};

  sample.bulk_out.stop = (xhci_stop_event_state_t){
    .armed = true,
    .slot_id = 2U,
    .endpoint_id = XHCI_BULK_OUT_DCI
  };

  sample.bulk_out.ring.pages = 1U;
  sample.bulk_out.ring.bus = 0x1000ULL;

  // A forced stopped event outside the original
  // transfer ring must be rejected.
  event.completion_code = XHCI_COMPLETION_STOPPED;
  event.parameter = 0x2000ULL;

  if (xhci_route_completion(&event, &sample, &waiter, 1U) !=
      XHCI_ROUTE_INVALID || sample.bulk_out.stop.received || waiter.completed)
    return false;

  // The controller may identify its dequeue
  // position instead of the outstanding TD.
  event.parameter = 0x1010ULL;

  if (xhci_route_completion(&event, &sample, &waiter, 1U) !=
      XHCI_ROUTE_STOPPED || !sample.bulk_out.stop.received || waiter.completed)
    return false;

  // Event delivery alone must not release the
  // original Bulk OUT completion owner.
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

  if (!xhci_bulk_out_owner_pending(&sample))
    return false;

  // Simulate successful command completion and
  // a verified Stopped endpoint context.
  sample.bulk_out.stop.armed = false;

  xhci_command_completion_t completion = {
    .slot_id = 2U
  };

  if (!xhci_stop_verified(XHCI_COMMAND_OK, &completion, &sample.bulk_out.stop,
          2U, XHCI_BULK_OUT_DCI, XHCI_EP_STATE_STOPPED))
    return false;

  if (!xhci_bulk_out_stop_reconcile(&sample, &sample.bulk_out.stop, true))
    return false;

  if (waiter.active || sample.bulk_out.active ||
      sample.bulk_out.waiter ||
      sample.bulk_out.buffer.owner != DMA_OWNER_DEVICE)
    return false;

  // A later event for the retired TD must not
  // acquire a new owner. The live dispatcher
  // would treat this as an unmatched-event fault.
  event.parameter = 0x1000ULL;
  event.completion_code = XHCI_COMPLETION_SUCCESS;

  if (xhci_route_completion(&event, &sample, &waiter, 1U) !=
      XHCI_ROUTE_UNMATCHED)
    return false;

  // A stopped event can also match the pending
  // TD directly. Both event forms must work.
  sample = (xhci_device_t){0};
  sample.slot_id = 2U;

  waiter = (xhci_event_waiter_t){
    .active = true,
    .type = XHCI_TRB_TRANSFER_EVENT,
    .slot_id = 2U,
    .endpoint_id = XHCI_BULK_OUT_DCI,
    .trb_address = 0x1000ULL
  };

  sample.bulk_out.stop = (xhci_stop_event_state_t){
    .armed = true,
    .slot_id = 2U,
    .endpoint_id = XHCI_BULK_OUT_DCI
  };

  event = (xhci_event_t){
    .type = XHCI_TRB_TRANSFER_EVENT,
    .slot_id = 2U,
    .parameter = 0x1000ULL,
    .control = (uint32_t)XHCI_BULK_OUT_DCI << 16,
    .completion_code = XHCI_COMPLETION_STOPPED
  };

  if (xhci_route_completion(&event, &sample, &waiter, 1U) !=
      XHCI_ROUTE_MATCHED || !waiter.completed || !sample.bulk_out.stop.received)
    return false;

  // A late EP0 completion must pass through the
  // same dispatcher and reconcile its original
  // owner exactly once.
  sample = (xhci_device_t){0};
  sample.slot_id = 2U;

  waiter = (xhci_event_waiter_t){
    .active = true,
    .type = XHCI_TRB_TRANSFER_EVENT,
    .slot_id = 2U,
    .endpoint_id = 1U,
    .trb_address = 0x3000ULL
  };

  sample.ep0.completion = (xhci_ep0_completion_t){
    .submitted = true,
    .uncertain = true,
    .waiter = &waiter
  };

  event = (xhci_event_t){
    .type = XHCI_TRB_TRANSFER_EVENT,
    .slot_id = 2U,
    .parameter = 0x3000ULL,
    .control = 1U << 16,
    .completion_code = XHCI_COMPLETION_SUCCESS
  };

  if (xhci_route_completion(&event, &sample, &waiter, 1U) !=
      XHCI_ROUTE_MATCHED)
    return false;

  if (!sample.ep0.completion.completion_seen ||
      sample.ep0.completion.uncertain ||
      sample.ep0.completion.waiter ||
      sample.ep0.completion.late_completions != 1U ||
      waiter.active)
    return false;

  // Command completions must continue to use
  // their own controller-level waiter.
  waiter = (xhci_event_waiter_t){
    .active = true,
    .type = XHCI_TRB_COMMAND_EVENT,
    .trb_address = 0x4000ULL
  };

  event = (xhci_event_t){
    .type = XHCI_TRB_COMMAND_EVENT,
    .parameter = 0x4000ULL,
    .completion_code = XHCI_COMPLETION_SUCCESS
  };

  if (xhci_route_completion(&event, NULL, &waiter, 1U) !=
      XHCI_ROUTE_MATCHED || !waiter.completed)
    return false;

  return true;
}
#endif

xhci_stop_result_t xhci_downstream_stop_bulk_out(
    uint8_t slot_id, xhci_stop_info_t *info) {
  const xhci_controller_status_t *health = xhci_controller_status();

  if (!info)
    return XHCI_STOP_NOT_READY;

  *info = (xhci_stop_info_t){
    .command_result = XHCI_COMMAND_UNAVAILABLE
  };

  xhci_device_t *device = xhci_downstream_by_slot(slot_id);
  if (!device)
    return XHCI_STOP_NOT_READY;

  xhci_stop_event_state_t *stop = &device->bulk_out.stop;

  if (device->lifecycle.stop_out_attempted)
    return XHCI_STOP_ALREADY_ATTEMPTED;

  if (!device->lifecycle.quiesced || device->lifecycle.slot_disabled ||
      !device->addressed || !device->bulk_out.ready ||
      device->slot_id == 0U || !health->running || !health->verified ||
      health->dispatch_fault != XHCI_DISPATCH_NONE ||
      health->command_outstanding || health->command_ring_failed)
    return XHCI_STOP_NOT_READY;

  // Idle endpoint stopping remains supported.
  // An active transfer requires an exclusively
  // owned, still-pending completion waiter.
  bool cancelling = device->bulk_out.active;
  if (device->ep0.active || device->ep0.completion.uncertain ||
      device->ep0.completion.waiter)
    return XHCI_STOP_BUSY;

  if (cancelling && (!xhci_bulk_out_owner_pending(device) ||
       device->bulk_out.buffer.owner != DMA_OWNER_DEVICE))
    return XHCI_STOP_BUSY;

  if (!cancelling && device->bulk_out.waiter)
    return XHCI_STOP_BUSY;

  // When cancelling, exactly one Bulk OUT waiter
  // may remain: the owner of the original TD.
  //
  // An independent Bulk IN receiver may still be
  // pending. The lifecycle will stop it later.
  for (unsigned int i = 0U; i < XHCI_EVENT_WAITERS; i++) {
    const xhci_event_waiter_t *waiter = xhci_completion_at(i);

    if (!waiter->active || waiter->slot_id != device->slot_id ||
        waiter->endpoint_id != XHCI_BULK_OUT_DCI)
      continue;

    if (!cancelling || waiter != device->bulk_out.waiter)
      return XHCI_STOP_BUSY;
  }

  uint8_t in_state = 0U;
  uint8_t out_state = 0U;

  if (!xhci_downstream_endpoint_states(device, &in_state, &out_state))
    return XHCI_STOP_NOT_READY;

  info->slot_id = device->slot_id;
  info->endpoint_id = XHCI_BULK_OUT_DCI;
  info->before_state = out_state;

  // Stop Endpoint is meaningful here only when
  // the endpoint is currently Running.
  if (out_state != 1U)
    return XHCI_STOP_INVALID_STATE;

  xhci_trb_t command = {
    .parameter = 0U,
    .status = 0U,
    .control = (XHCI_TRB_STOP_ENDPOINT << XHCI_TRB_TYPE_SHIFT) |
        ((uint32_t)XHCI_BULK_OUT_DCI << 16) |
        ((uint32_t)device->slot_id << 24)
  };

  device->lifecycle.stop_out_attempted = true;
  *stop = (xhci_stop_event_state_t){
    .armed = true,
    .slot_id = device->slot_id,
    .endpoint_id = XHCI_BULK_OUT_DCI
  };

  xhci_command_completion_t completion = {0};
  xhci_command_result_t status = xhci_command_submit(&command, &completion);

  info->command_result = status;
  info->completion_code = completion.completion_code;
  stop->armed = false;
  info->stop_event_received = stop->received;
  info->stop_event_code = stop->completion_code;
  info->stop_event_trb = stop->trb_address;

  if (status != XHCI_COMMAND_OK || completion.slot_id != device->slot_id)
    return XHCI_STOP_COMMAND_FAILED;

  // A successful Stop Endpoint command must have
  // generated its stopped Transfer Event.
  if (!stop->received)
    return XHCI_STOP_VERIFY_FAILED;

  if (!xhci_downstream_endpoint_states(device, &in_state, &out_state))
    return XHCI_STOP_VERIFY_FAILED;

  info->after_state = out_state;
  if (!xhci_stop_verified(status, &completion, stop,
          device->slot_id, XHCI_BULK_OUT_DCI, out_state))
    return XHCI_STOP_VERIFY_FAILED;

  if (cancelling && !xhci_bulk_out_stop_reconcile(device, stop, true))
    return XHCI_STOP_VERIFY_FAILED;

  return XHCI_STOP_OK;
}

xhci_stop_result_t xhci_downstream_stop_bulk_in(
    uint8_t slot_id, xhci_stop_info_t *info) {
  const xhci_controller_status_t *health = xhci_controller_status();

  if (!info)
    return XHCI_STOP_NOT_READY;

  *info = (xhci_stop_info_t){
    .command_result = XHCI_COMMAND_UNAVAILABLE
  };

  xhci_device_t *device = xhci_downstream_by_slot(slot_id);
  if (!device)
    return XHCI_STOP_NOT_READY;

  xhci_stop_event_state_t *stop = &device->bulk_in.stop;

  if (device->lifecycle.stop_in_attempted)
    return XHCI_STOP_ALREADY_ATTEMPTED;

  if (!device->lifecycle.quiesced || device->lifecycle.slot_disabled ||
      !device->addressed || !device->bulk_in.ready ||
      !device->bulk_in.receiver.started || device->slot_id == 0U ||
      !health->running || !health->verified ||
      health->command_outstanding || health->command_ring_failed ||
      health->dispatch_fault != XHCI_DISPATCH_NONE)
    return XHCI_STOP_NOT_READY;

  // A completed waiter should be reconciled,
  // not cancelled.
  if (device->bulk_in.receiver.state != XHCI_BULK_IN_PENDING ||
      !device->bulk_in.receiver.waiter || device->bulk_in.receiver.waiter->completed ||
      device->ep0.active || device->bulk_out.active)
    return XHCI_STOP_BUSY;

  // Other outstanding operations must not
  // interfere with this cancellation.
  for (unsigned int i = 0U; i < XHCI_EVENT_WAITERS; i++) {
    const xhci_event_waiter_t *waiter = xhci_completion_at(i);
    if (!waiter->active || waiter == device->bulk_in.receiver.waiter)
      continue;
    if (waiter->slot_id == device->slot_id)
      return XHCI_STOP_BUSY;
  }

  uint8_t in_state = 0U;
  uint8_t out_state = 0U;

  if (!xhci_downstream_endpoint_states(device, &in_state, &out_state))
    return XHCI_STOP_NOT_READY;

  info->slot_id = device->slot_id;
  info->endpoint_id = XHCI_BULK_IN_DCI;
  info->before_state = in_state;

  // Only a Running endpoint requires stopping.
  if (in_state != 1U)
    return XHCI_STOP_INVALID_STATE;

  xhci_trb_t command = {
    .parameter = 0U,
    .status = 0U,
    .control = (XHCI_TRB_STOP_ENDPOINT << XHCI_TRB_TYPE_SHIFT) |
        ((uint32_t)XHCI_BULK_IN_DCI << 16) | ((uint32_t)device->slot_id << 24)
  };

  device->lifecycle.stop_in_attempted = true;

  *stop = (xhci_stop_event_state_t){
    .armed = true,
    .slot_id = device->slot_id,
    .endpoint_id = XHCI_BULK_IN_DCI
  };

  xhci_command_completion_t completion = {0};
  xhci_command_result_t status = xhci_command_submit(&command, &completion);

  stop->armed = false;

  info->command_result = status;
  info->completion_code = completion.completion_code;
  info->stop_event_received = stop->received;
  info->stop_event_code = stop->completion_code;
  info->stop_event_trb = stop->trb_address;

  if (status != XHCI_COMMAND_OK || completion.slot_id != device->slot_id)
    return XHCI_STOP_COMMAND_FAILED;

  if (!stop->received)
    return XHCI_STOP_VERIFY_FAILED;

  if (!xhci_downstream_endpoint_states(device, &in_state, &out_state))
    return XHCI_STOP_VERIFY_FAILED;

  info->after_state = in_state;
  if (!xhci_stop_verified(status, &completion, stop,
          device->slot_id, XHCI_BULK_IN_DCI, in_state))
    return XHCI_STOP_VERIFY_FAILED;

  // The controller has stopped executing this
  // endpoint. Reconcile its software owner.
  if (device->bulk_in.receiver.waiter && device->bulk_in.receiver.waiter->completed) {
    xhci_in_reconcile_result_t result = xhci_bulk_in_quiesced_reconcile_device(device);
    if (result != XHCI_IN_RECONCILE_OK)
      return XHCI_STOP_VERIFY_FAILED;
  } else if (device->bulk_in.receiver.waiter && device->bulk_in.receiver.state == XHCI_BULK_IN_PENDING) {
    // The stopped event described the dequeue
    // position, not the pending receive TD.
    // Stop Endpoint completed successfully,
    // so this TD can no longer execute.
    xhci_waiter_release(device->bulk_in.receiver.waiter);
    device->bulk_in.receiver.waiter = NULL;
    device->bulk_in.receiver.info.completion_code = stop->completion_code;
    device->bulk_in.receiver.info.event_parameter = stop->trb_address;
    device->bulk_in.receiver.state = XHCI_BULK_IN_FAILED;
    device->bulk_in.receiver.failed = true;
  } else {
    return XHCI_STOP_VERIFY_FAILED;
  }

  return XHCI_STOP_OK;
}

xhci_disable_result_t xhci_downstream_disable(uint8_t slot_id,
    xhci_disable_info_t *info) {
  const xhci_controller_status_t *health = xhci_controller_status();

  if (!info)
    return XHCI_DISABLE_NOT_READY;

  *info = (xhci_disable_info_t){
    .command_result = XHCI_COMMAND_UNAVAILABLE
  };

  // Only the confirmed owner of this hardware
  // slot may submit its Disable Slot command.
  xhci_device_t *device = xhci_downstream_by_slot(slot_id);
  if (!device)
    return XHCI_DISABLE_NOT_READY;
  if (device->lifecycle.disable_attempted)
    return XHCI_DISABLE_ALREADY_ATTEMPTED;

  if (!device->lifecycle.quiesced || device->lifecycle.slot_disabled ||
      device->slot_id == 0U || !health->running ||
      !health->verified || health->command_outstanding ||
      health->command_ring_failed || device->ep0.active ||
      device->bulk_out.active)
    return XHCI_DISABLE_NOT_READY;

  // An EP0 fault must have a definitive terminal
  // outcome before Disable Slot is permitted.
  //
  // Enumeration recovery and hardware teardown
  // use the same authoritative decision.
  if (device->ep0.failed && xhci_downstream_ep0_recovery(device->slot_id) ==
          XHCI_EP0_RECOVERY_BLOCKED)
    return XHCI_DISABLE_NOT_READY;

  // Outstanding completions must retain their owners.
  // Do not disable the slot while a waiter is active.
  for (unsigned int i = 0U; i < XHCI_EVENT_WAITERS; i++) {
    const xhci_event_waiter_t *waiter = xhci_completion_at(i);

    if (waiter->active && waiter->slot_id == device->slot_id)
      return XHCI_DISABLE_BUSY;
  }

  xhci_trb_t command = {
    .parameter = 0U,
    .status = 0U,
    .control = (XHCI_TRB_DISABLE_SLOT << XHCI_TRB_TYPE_SHIFT) |
        ((uint32_t)device->slot_id << 24)
  };

  info->slot_id = device->slot_id;

  // Set before submission. A timeout leaves the controller's
  // state uncertain, so we must not blindly retry.
  device->lifecycle.disable_attempted = true;
  xhci_command_completion_t completion = {0};
  xhci_command_result_t status = xhci_command_submit(&command, &completion);
  info->command_result = status;
  info->completion_code = completion.completion_code;

  if (!xhci_disable_commit(device, status, &completion))
    return XHCI_DISABLE_COMMAND_FAILED;

  return XHCI_DISABLE_OK;
}

xhci_recycle_result_t xhci_downstream_recycle(uint8_t slot_id) {
  const xhci_controller_status_t *health = xhci_controller_status();
  // Recycling must target the original device
  // context, even though its USB device record
  // has already been detached.
  xhci_device_t *device = xhci_downstream_by_slot(slot_id);

  if (!device)
    return XHCI_RECYCLE_NOT_READY;

  if (!device->lifecycle.slot_disabled || !device->lifecycle.cleaned ||
      !device->lifecycle.quiesced || !health->running || !health->verified ||
      health->command_outstanding || health->command_ring_failed || device->slot_id == 0U)
    return XHCI_RECYCLE_NOT_READY;

  if (device->bulk_in.receiver.started || device->bulk_in.receiver.waiter || device->ep0.active ||
      device->bulk_out.active)
    return XHCI_RECYCLE_BUSY;

  // No completion owner may remain for this slot.
  for (unsigned int i = 0U; i < XHCI_EVENT_WAITERS; i++) {
    const xhci_event_waiter_t *waiter = xhci_completion_at(i);
    if (waiter->active && waiter->slot_id == device->slot_id)
      return XHCI_RECYCLE_BUSY;
  }

  // Every allocation belonging to this device
  // must have been released before its software
  // context can be discarded.
  if (device->input.pages || device->output.pages ||
      device->ep0.ring.pages || device->ep0.buffer.pages ||
      device->bulk_in.ring.pages || device->bulk_out.ring.pages ||
      device->bulk_in.buffer.pages || device->bulk_out.buffer.pages ||
      device->interrupt.ring.pages || device->interrupt.buffer.pages)
    return XHCI_RECYCLE_BUSY;

  const dma_buffer_t *dcbaa_buffer = xhci_controller_dcbaa();
  if (dcbaa_buffer->owner != DMA_OWNER_DEVICE)
    return XHCI_RECYCLE_DMA_FAILED;

  cache_info_t cache;
  if (!xhci_cache_get_page_geometry(&cache))
    return XHCI_RECYCLE_DMA_FAILED;

  // Disable Slot has succeeded. Remove the
  // obsolete Output Device Context pointer.
  uint64_t *dcbaa = dcbaa_buffer->virtual;
  uint8_t slot = device->slot_id;
  dcbaa[slot] = 0ULL;
  uintptr_t address = (uintptr_t)&dcbaa[slot];
  address &= ~(uintptr_t)(cache.data_line_size - 1U);
  if (!cache_clean((const void *)address, cache.data_line_size))
    return XHCI_RECYCLE_DMA_FAILED;

  xhci_barrier();

  // All downstream allocations have been freed.
  // Discard the old software device context,
  // including its receiver, lifecycle and
  // Stop Endpoint observations.
  *device = (xhci_device_t){0};

  return XHCI_RECYCLE_OK;
}

static uint32_t xhci_device_dma_pages(const xhci_device_t *device) {
  return device->input.pages + device->output.pages + device->ep0.ring.pages +
      device->ep0.buffer.pages + device->bulk_in.ring.pages +
      device->bulk_out.ring.pages + device->bulk_in.buffer.pages +
      device->bulk_out.buffer.pages + device->interrupt.ring.pages +
      device->interrupt.buffer.pages;
}

bool xhci_resource_get_info(xhci_resource_info_t *info) {
  const xhci_controller_status_t *health = xhci_controller_status();
  if (!info)
    return false;

  *info = (xhci_resource_info_t){0};
  info->controller_running = health->running;
  info->command_outstanding = health->command_outstanding;
  info->command_ring_failed = health->command_ring_failed;
  info->dispatch_failed = health->dispatch_fault != XHCI_DISPATCH_NONE;
  info->downstream_capacity = XHCI_MAX_DEVICES - 1U;
  info->waiter_capacity = XHCI_EVENT_WAITERS;
  xhci_completion_stats_t completion_stats;
  xhci_completion_get_stats(&completion_stats);
  info->waiter_high_water = completion_stats.high_water;
  info->command_waiter_reserve = XHCI_COMMAND_WAITER_RESERVE;
  info->waiter_capacity_rejections = completion_stats.capacity_rejections;
  info->waiter_duplicate_rejections = completion_stats.duplicate_rejections;
  info->waiter_invalid_rejections = completion_stats.invalid_rejections;
  info->controller_dma_pages = xhci_controller_dma_pages();
  info->hub_dma_pages = xhci_device_dma_pages(&internal_hub);

  // Entry zero is the permanent internal hub.
  // Account for downstream contexts separately.
  for (unsigned int i = 1U; i < XHCI_MAX_DEVICES; i++) {
    const xhci_device_t *device = &devices[i];
    if (xhci_device_context_available(device))
      info->downstream_free++;
    else
      info->downstream_owned++;

    if (device->slot_id != 0U)
      info->assigned_slots++;
    else if (device->lifecycle.slot_requested)
      info->pending_slots++;

    info->downstream_dma_pages += xhci_device_dma_pages(device);
  }

  // Event waiters live in a shared pool.
  // Attribute transfer waiters to the context
  // owning their recorded hardware slot.
  for (unsigned int i = 0U; i < XHCI_EVENT_WAITERS; i++) {
    const xhci_event_waiter_t *waiter = xhci_completion_at(i);

    if (!waiter->active)
      continue;

    info->active_waiters++;

    if (waiter->completed)
      info->completed_waiters++;

    if (waiter->type == XHCI_TRB_COMMAND_EVENT) {
      info->command_waiters++;
      continue;
    }

    if (waiter->type != XHCI_TRB_TRANSFER_EVENT) {
      info->orphan_waiters++;
      continue;
    }

    xhci_device_t *owner = xhci_device_by_slot(waiter->slot_id);
    if (owner == &internal_hub)
      info->hub_waiters++;
    else if (owner)
      info->downstream_waiters++;
    else
      info->orphan_waiters++;
  }

  return true;
}

xhci_device_t *xhci_device_at(unsigned int index) {
  return index < XHCI_MAX_DEVICES ? &devices[index] : NULL;
}

xhci_device_t *xhci_internal_hub(void) { return &internal_hub; }

bool xhci_internal_hub_configured(void) { return hub_configured; }

