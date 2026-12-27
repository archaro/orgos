#include "development_config.h"
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "timer.h"
#include "cache.h"
#include "xhci.h"
#include "xhci_transfer.h"
#include "xhci_hw.h"
#include "xhci_io.h"
#include "xhci_driver.h"
#include "xhci_device_internal.h"
#include "xhci_endpoint_internal.h"
#include "xhci_dma_diag.h"
#include "mmio.h"
#include "irq.h"
#include "pcie.h"

// The VL805 BAR is assigned PCI bus address 0xC0000000, mapped by the
// BCM2711 outbound window to CPU PA 0x600000000 after pcie_map_xhci().
#define XHCI_BASE 0x600000000ULL
#define XHCI_PORT_EVENT_QUEUE_CAPACITY 16U

// Private controller allocation layouts; no external DMA ownership API.
// Current implementation supports the 31 scratchpad
// buffers reported by the Raspberry Pi 4B's VL805.
// Larger requirements are rejected rather than
// silently truncated.
#define XHCI_MAX_SCRATCHPADS 31U

typedef struct {
  uint64_t base;
  uint32_t size;
  uint32_t reserved;
} xhci_erst_entry_t;

typedef struct {
  dma_buffer_t command_ring;
  dma_buffer_t event_ring;
  dma_buffer_t erst;
  dma_buffer_t dcbaa;
  dma_buffer_t scratchpad_array;
  dma_buffer_t scratchpads[XHCI_MAX_SCRATCHPADS];
  unsigned int scratchpad_count;
} xhci_dma_t;

typedef enum {
  XHCI_EVENT_NONE,
  XHCI_EVENT_READY,
  XHCI_EVENT_ERROR
} xhci_event_result_t;

typedef enum {
  XHCI_DISPATCH_FOREGROUND,
  XHCI_DISPATCH_SYNCHRONOUS,
  XHCI_DISPATCH_PORT_WAIT
} xhci_dispatch_origin_t;

static xhci_dma_t controller_dma;
static xhci_controller_status_t controller_state;
static bool controller_configured;
static unsigned int command_index, event_index;
static unsigned int command_cycle = 1U, event_cycle = 1U;
static uint32_t completed_commands;
static struct {
  xhci_command_ref_t reference;
  xhci_command_async_info_t info;
  xhci_event_waiter_t *waiter;
  uint64_t started;
  uint8_t operational;
} command_operation;
static uint64_t last_command_operation;
static void command_progress(void);

static xhci_event_stats_t event_stats;
static xhci_event_latency_stats_t event_latency_stats;
static uint32_t event_latency_last_irq;
static xhci_event_t port_event_queue[XHCI_PORT_EVENT_QUEUE_CAPACITY];
static unsigned int port_event_count;
_Static_assert(sizeof(xhci_trb_t) == 16, "xHCI TRB must be 16 bytes");
_Static_assert(sizeof(xhci_erst_entry_t) == 16, "xHCI ERST entry must be 16 bytes");

static void xhci_write64(uint32_t offset, uint64_t value);
static uint64_t xhci_read64(uint32_t offset);
static bool xhci_dma_release(xhci_dma_t *dma);
static bool xhci_dma_prepare(xhci_dma_t *dma);
static void xhci_dma_cancel_handoff(xhci_dma_t *dma);
static bool xhci_dma_handoff(xhci_dma_t *dma);
static bool xhci_command_link_cycle(unsigned int cycle);
static xhci_event_result_t xhci_event_poll(xhci_event_t *result);
static bool xhci_event_record(const xhci_event_t *event);
static bool xhci_port_event_enqueue(const xhci_event_t *event);
static bool xhci_port_event_take(uint8_t port, xhci_event_t *result);
static xhci_dispatch_result_t xhci_dispatch_unhandled(
    const xhci_event_t *event);
static void xhci_event_latency_record(xhci_dispatch_origin_t origin);
static xhci_dispatch_result_t xhci_dispatch_one(
    xhci_dispatch_origin_t origin);

uint32_t xhci_read(uint32_t offset) {
  return mmio_read((uintptr_t)(XHCI_BASE + offset));
}

void xhci_write(uint32_t offset, uint32_t value) {
  mmio_write((uintptr_t)(XHCI_BASE + offset), value);
}

static void xhci_write64(uint32_t offset, uint64_t value) {
  xhci_write(offset, (uint32_t)value);
  xhci_write(offset + 4U, (uint32_t)(value >> 32));
}

static uint64_t xhci_read64(uint32_t offset) {
  uint32_t lo = xhci_read(offset);
  uint32_t hi = xhci_read(offset + 4U);
  return ((uint64_t)hi << 32) | lo;
}

bool xhci_probe(xhci_info_t *info) {
  if (!info)
    return false;

  *info = (xhci_info_t){0};

  // CAPLENGTH and HCIVERSION occupy the first
  // 32-bit capability register.
  // Bits  7:0  = CAPLENGTH
  // Bits 31:16 = HCIVERSION
  uint32_t cap = xhci_read(
      XHCI_CAPLENGTH_HCIVERSION);

  if (cap == 0xffffffffU || cap == 0)
    return false;

  // Operational registers must begin at a valid,
  // DWORD-aligned offset.
  // Firmware initialisation can temporarily make
  // capability-register reads unreliable. Never
  // use an unvalidated CAPLENGTH to form an
  // MMIO address.
  uint8_t caplength = (uint8_t)(cap & 0xffU);
  if (caplength < 0x20U || (caplength & 3U) != 0)
  return false;

  info->capability_length = caplength;
  info->version = (uint16_t)(cap >> 16);

  // HCSPARAMS1 contains:
  // Bits  7:0  = Maximum device slots
  // Bits 18:8  = Maximum interrupters
  // Bits 31:24 = Maximum ports
  uint32_t params = xhci_read(XHCI_HCSPARAMS1);

  info->max_slots = (uint8_t)(params & 0xffU);
  info->max_interrupters =
      (uint16_t)((params >> 8) & 0x7ffU);
  info->max_ports = (uint8_t)(params >> 24);

  // The doorbell and runtime register blocks
  // are at controller-reported offsets.
  info->doorbell_offset =
      xhci_read(XHCI_DBOFF) & ~3U;

  info->runtime_offset =
      xhci_read(XHCI_RTSOFF) & ~0x1fU;

  return true;
}

bool xhci_get_state(xhci_state_t *state) {
  if (!state)
    return false;

  xhci_info_t info;
  if (!xhci_probe(&info))
    return false;

  // We expect an xHCI operational-register
  // block beginning at the reported CAPLENGTH.
  if (info.capability_length < 0x20U || (info.capability_length & 3U) != 0)
    return false;

  uint32_t base = info.capability_length;
  state->command = xhci_read(base + XHCI_USBCMD);
  state->status = xhci_read(base + XHCI_USBSTS);
  state->pagesize = xhci_read(base + XHCI_PAGESIZE);
  state->config = xhci_read(base + XHCI_CONFIG);

  uint32_t lo = xhci_read(base + XHCI_CRCR_LO);
  uint32_t hi = xhci_read(base + XHCI_CRCR_HI);
  state->command_ring = ((uint64_t)hi << 32) | lo;
  lo = xhci_read(base + XHCI_DCBAAP_LO);
  hi = xhci_read(base + XHCI_DCBAAP_HI);
  state->dcbaa = ((uint64_t)hi << 32) | lo;
  state->hccparams1 = xhci_read(XHCI_HCCPARAMS1);
  return true;
}

bool xhci_port_count(uint8_t *count) {
  if (!count || !controller_state.running || !pcie_xhci_ready())
    return false;

  xhci_info_t info;
  if (!xhci_probe(&info) || info.max_ports == 0)
    return false;

  *count = info.max_ports;
  return true;
}

bool xhci_port_read(uint8_t number, xhci_port_t *port) {
  if (!port)
    return false;

  *port = (xhci_port_t){0};

  uint8_t count;
  if (!xhci_port_count(&count) || number == 0 || number > count)
    return false;

  xhci_info_t info;
  if (!xhci_probe(&info))
    return false;

  uint32_t offset = info.capability_length + XHCI_PORTSC_BASE +
      (uint32_t)(number - 1U) * XHCI_PORT_STRIDE;

  uint32_t value = xhci_read(offset);
  port->number = number;
  port->portsc = value;
  port->connected = (value & XHCI_PORT_CCS) != 0;
  port->enabled = (value & XHCI_PORT_PED) != 0;
  port->overcurrent = (value & XHCI_PORT_OCA) != 0;
  port->resetting = (value & XHCI_PORT_PR) != 0;
  port->powered = (value & XHCI_PORT_PP) != 0;
  port->link_state = (uint8_t)((value >> 5) & 0x0fU);
  port->speed = (uint8_t)((value >> 10) & 0x0fU);
  port->indicator = (uint8_t)((value >> 14) & 0x03U);
  port->connect_change = (value & XHCI_PORT_CSC) != 0;
  port->enable_change = (value & XHCI_PORT_PEC) != 0;
  port->warm_reset_change = (value & XHCI_PORT_WRC) != 0;
  port->overcurrent_change = (value & XHCI_PORT_OCC) != 0;
  port->reset_change = (value & XHCI_PORT_PRC) != 0;
  port->link_change = (value & XHCI_PORT_PLC) != 0;
  port->config_error_change = (value & XHCI_PORT_CEC) != 0;

  return true;
}

xhci_port_clear_result_t xhci_port_clear(
    uint8_t number, xhci_port_clear_info_t *result) {

  if (!result)
    return XHCI_PORT_CLEAR_UNAVAILABLE;

  *result = (xhci_port_clear_info_t){0};

  if (!controller_state.running || !controller_state.verified)
    return XHCI_PORT_CLEAR_NOT_RUNNING;

  if (!pcie_xhci_ready() || !pcie_xhci_bar_valid())
    return XHCI_PORT_CLEAR_UNAVAILABLE;

  xhci_info_t info;
  if (!xhci_probe(&info) || number == 0U || number > info.max_ports)
    return XHCI_PORT_CLEAR_UNAVAILABLE;

  uint32_t op = info.capability_length;
  uint32_t usbcmd = xhci_read(op + XHCI_USBCMD);
  uint32_t usbsts = xhci_read(op + XHCI_USBSTS);
  if (!(usbcmd & XHCI_CMD_RUN) ||
      (usbsts & (XHCI_STS_HALTED | XHCI_STS_CNR | XHCI_STS_HOST_ERROR)))
    return XHCI_PORT_CLEAR_NOT_RUNNING;

  uint32_t offset = op + XHCI_PORTSC_BASE +
      (uint32_t)(number - 1U) * XHCI_PORT_STRIDE;

  result->before = xhci_read(offset);
  result->after = result->before;

  if (result->before & XHCI_PORT_PR)
    return XHCI_PORT_CLEAR_RESET_ACTIVE;

  // The seven change flags occupy bits 17-23.
  // Only bits currently set will be acknowledged.
  const uint32_t changes = XHCI_PORT_CSC | XHCI_PORT_PEC |
      XHCI_PORT_WRC | XHCI_PORT_OCC | XHCI_PORT_PRC |
      XHCI_PORT_PLC | XHCI_PORT_CEC;

  result->acknowledged = result->before & changes;

  if (result->acknowledged == 0)
    return XHCI_PORT_CLEAR_OK;

  // Preserve ordinary RW fields. Never write back PED, PR,
  // LWS or WPR; those bits have control side effects.
  const uint32_t preserve = XHCI_PORT_PP | (3U << 14) | (7U << 25);
  uint32_t value = (result->before & preserve) | result->acknowledged;

  xhci_write(offset, value);
  xhci_barrier();

  result->after = xhci_read(offset);
  // A concurrent hardware change could set a new flag here.
  // Report the actual result rather than silently retrying.
  if (result->after & result->acknowledged)
    return XHCI_PORT_CLEAR_FAILED;

  return XHCI_PORT_CLEAR_OK;
}

xhci_port_reset_result_t xhci_port_reset(
    uint8_t number, xhci_port_reset_info_t *result) {

  if (!result)
    return XHCI_PORT_RESET_UNAVAILABLE;

  *result = (xhci_port_reset_info_t){0};

  if (!controller_state.running || !controller_state.verified)
    return XHCI_PORT_RESET_NOT_RUNNING;

  if (!pcie_xhci_ready() || !pcie_xhci_bar_valid())
    return XHCI_PORT_RESET_UNAVAILABLE;

  xhci_info_t info;
  if (!xhci_probe(&info))
    return XHCI_PORT_RESET_UNAVAILABLE;

  // Initially support only the internal USB 2.0 hub on Port 1.
  // We will generalise port reset once enumeration is working.
  if (number != 1U || number > info.max_ports)
    return XHCI_PORT_RESET_UNAVAILABLE;

  uint32_t op = info.capability_length;
  uint32_t usbcmd = xhci_read(op + XHCI_USBCMD);
  uint32_t usbsts = xhci_read(op + XHCI_USBSTS);
  if (!(usbcmd & XHCI_CMD_RUN) ||
      (usbsts & (XHCI_STS_HALTED | XHCI_STS_CNR | XHCI_STS_HOST_ERROR)))
    return XHCI_PORT_RESET_NOT_RUNNING;

  uint32_t offset = op + XHCI_PORTSC_BASE +
      (uint32_t)(number - 1U) * XHCI_PORT_STRIDE;

  result->before = xhci_read(offset);
  result->after = result->before;
  result->controller_status = usbsts;

  if (!(result->before & XHCI_PORT_CCS))
    return XHCI_PORT_RESET_DISCONNECTED;

  if (!(result->before & XHCI_PORT_PP))
    return XHCI_PORT_RESET_NOT_POWERED;

  if (result->before & XHCI_PORT_PED)
    return XHCI_PORT_RESET_ALREADY_ENABLED;

  // Preserve writable configuration fields only. Status-change
  // bits are write-one-to-clear and must not be copied back.
  // LWS remains zero, so the existing link state is not written.
  uint32_t writable = XHCI_PORT_PP | (3U << 14) | (7U << 25);
  uint32_t value = (result->before & writable) | XHCI_PORT_PR;
  uint64_t started = timer_now_us();

  // Set Port Reset. Hardware clears PR when reset completes.
  xhci_write(offset, value);
  xhci_barrier();

  while (timer_now_us() - started < XHCI_PORT_RESET_TIMEOUT_US) {
    uint32_t current = xhci_read(offset);
    uint32_t status = xhci_read(op + XHCI_USBSTS);
    result->after = current;
    result->controller_status = status;
    result->elapsed_us = timer_now_us() - started;
    if (status & (XHCI_STS_HALTED | XHCI_STS_HOST_ERROR))
      return XHCI_PORT_RESET_FAILED;
    if (!(current & XHCI_PORT_CCS))
      return XHCI_PORT_RESET_DISCONNECTED;
    if (!(current & XHCI_PORT_PR)) {
      if (current & XHCI_PORT_PED)
        return XHCI_PORT_RESET_OK;
      return XHCI_PORT_RESET_FAILED;
    }
    timer_delay_ms(1);
  }
  result->after = xhci_read(offset);
  result->controller_status = xhci_read(op + XHCI_USBSTS);
  result->elapsed_us = timer_now_us() - started;

  return XHCI_PORT_RESET_TIMEOUT;
}

static bool xhci_dma_release(xhci_dma_t *dma) {
  if (!dma)
    return false;

  if (dma->scratchpad_count > XHCI_MAX_SCRATCHPADS)
    return false;

  bool ok = true;

  // Release scratchpad pages before their pointer array.
  // Each allocation must still belong to the CPU.
  for (unsigned int i = 0;
      i < dma->scratchpad_count; i++) {
    if (dma->scratchpads[i].pages && !dma_free(&dma->scratchpads[i]))
      ok = false;
  }

  if (dma->scratchpad_array.pages && !dma_free(&dma->scratchpad_array))
    ok = false;

  if (dma->dcbaa.pages && !dma_free(&dma->dcbaa))
    ok = false;

  if (dma->erst.pages && !dma_free(&dma->erst))
    ok = false;

  if (dma->event_ring.pages && !dma_free(&dma->event_ring))
    ok = false;

  if (dma->command_ring.pages && !dma_free(&dma->command_ring))
    ok = false;

  return ok;
}

static bool xhci_dma_prepare(xhci_dma_t *dma) {
  if (!dma)
    return false;

  *dma = (xhci_dma_t){0};

  // Discover the controller's actual scratchpad
  // requirement from HCSPARAMS2.
  if (!pcie_xhci_ready())
    return false;

  xhci_info_t info;
  if (!xhci_probe(&info))
    return false;

  uint32_t params = xhci_read(XHCI_HCSPARAMS2);
  unsigned int scratchpad_count =
      (((params >> 21) & 0x1fU) << 5) | ((params >> 27) & 0x1fU);

  if (scratchpad_count > XHCI_MAX_SCRATCHPADS)
    return false;

  // Existing controller structures.
  if (!dma_alloc(PAGE_SIZE, 64, &dma->command_ring))
    goto fail;

  if (!dma_alloc(PAGE_SIZE, 64, &dma->event_ring))
    goto fail;

  if (!dma_alloc(PAGE_SIZE, 64, &dma->erst))
    goto fail;

  if (!dma_alloc(PAGE_SIZE, 64, &dma->dcbaa))
    goto fail;

  // Configure the command ring's final Link TRB.
  xhci_trb_t *commands = (xhci_trb_t *)dma->command_ring.virtual;
  xhci_trb_t *link = &commands[XHCI_RING_TRBS - 1U];
  link->parameter = dma->command_ring.bus;
  link->status = 0;
  link->control =
      (XHCI_TRB_LINK << XHCI_TRB_TYPE_SHIFT) |
      XHCI_TRB_TOGGLE_CYCLE | XHCI_TRB_CYCLE;

  // Configure the single-segment event ring.
  xhci_erst_entry_t *erst = (xhci_erst_entry_t *)dma->erst.virtual;
  erst[0].base = dma->event_ring.bus;
  erst[0].size = XHCI_RING_TRBS;
  erst[0].reserved = 0;

  // The DCBAA, scratchpad pointer array and
  // scratchpad pages are initialised to zero by
  // dma_alloc().
  uint64_t *dcbaa = (uint64_t *)dma->dcbaa.virtual;
  if (scratchpad_count != 0) {
    // Allocate a complete page for the pointer array.
    // It must be 64-byte aligned.
    if (!dma_alloc(PAGE_SIZE, 64, &dma->scratchpad_array))
      goto fail;
    uint64_t *pointers = (uint64_t *)dma->scratchpad_array.virtual;
    // Allocate each scratchpad page separately.
    // Record each success immediately so partial
    // failure can be cleaned up correctly.
    for (unsigned int i = 0;
        i < scratchpad_count; i++) {
      if (!dma_alloc(PAGE_SIZE, PAGE_SIZE, &dma->scratchpads[i]))
        goto fail;
      dma->scratchpad_count++;
      // The controller must receive a PCIe bus
      // address, not a CPU virtual address.
      pointers[i] = dma->scratchpads[i].bus;
    }
    // DCBAA entry zero points to the scratchpad
    // pointer array, not to an individual page.
    dcbaa[0] = dma->scratchpad_array.bus;
  }
  return true;

fail:
  xhci_dma_release(dma);
  return false;
}

bool xhci_check_readiness(xhci_readiness_t *result) {
  if (!result)
    return false;

  xhci_info_t info;

  if (!xhci_probe(&info))
    return false;

  uint32_t params = xhci_read(XHCI_HCSPARAMS2);
  result->hcsparams2 = params;

  // HCSPARAMS2 scratchpad count is split between
  // bits [25:21] and [31:27].
  result->scratchpad_buffers = (((params >> 21) & 0x1fU) << 5) |
      ((params >> 27) & 0x1fU);

  // Poll CNR for up to one second.
  // Do not write any controller registers.
  uint64_t deadline = timer_now_us() + 1000000ULL;
  uint32_t status;
  do {
    status = xhci_read(info.capability_length + XHCI_USBSTS);
    if (!(status & XHCI_STS_CNR))
      break;
    timer_delay_ms(1);
  } while (timer_now_us() < deadline);

  result->ready = (status & XHCI_STS_CNR) == 0;
  result->halted = (status & XHCI_STS_HALTED) != 0;
  return true;
}

bool xhci_protocol_get(unsigned int index, xhci_protocol_t *protocol,
    bool *found) {
  if (!protocol || !found)
    return false;

  *protocol = (xhci_protocol_t){0};
  *found = false;

  if (!pcie_xhci_ready() || !pcie_xhci_bar_valid())
    return false;

  xhci_info_t info;
  if (!xhci_probe(&info))
    return false;

  uint32_t hccparams = xhci_read(XHCI_HCCPARAMS1);
  uint32_t offset = ((hccparams >> 16) & 0xffffU) * 4U;
  if (offset == 0)
    return true;

  unsigned int protocol_index = 0;
  for (unsigned int hop = 0; hop < XHCI_EXT_CAP_MAX_HOPS; hop++) {
    if (offset < 0x20U || offset > XHCI_EXT_CAP_LIMIT - 4U)
      return false;

    uint32_t header = xhci_read(offset);
    uint8_t id = (uint8_t)(header & 0xffU);
    uint8_t next = (uint8_t)((header >> 8) & 0xffU);
    if (id == XHCI_EXT_CAP_PROTOCOL) {
      if (offset > XHCI_EXT_CAP_LIMIT - 16U)
        return false;

      if (protocol_index == index) {
        protocol->offset = offset;
        protocol->header = header;
        protocol->name = xhci_read(offset + 4U);
        protocol->ports = xhci_read(offset + 8U);
        protocol->slot = xhci_read(offset + 12U);
        protocol->major = (uint8_t)(header >> 24);
        protocol->minor = (uint8_t)((header >> 16) & 0xffU);
        protocol->first_port = (uint8_t)(protocol->ports & 0xffU);
        protocol->port_count = (uint8_t)((protocol->ports >> 8) & 0xffU);
        protocol->speed_id_count = (uint8_t)((protocol->ports >> 28) & 0x0fU);
        protocol->slot_type = (uint8_t)(protocol->slot & 0x1fU);
        *found = true;
        return true;
      }
      protocol_index++;
    }
    if (next == 0)
      return true;
    // Next pointers are positive DWORD offsets from the
    // current capability, not absolute BAR offsets.
    offset += (uint32_t)next * 4U;
  }

  // Reject an unexpectedly long or malformed chain.
  return false;
}

xhci_reset_result_t xhci_reset(xhci_reset_info_t *result) {
  if (!result)
    return XHCI_RESET_UNAVAILABLE;
 
  if (controller_configured)
    return XHCI_RESET_ALREADY_ACTIVE; 

  *result = (xhci_reset_info_t){0};

  // Require a configured PCIe link and VL805 BAR.
  if (!pcie_xhci_ready())
    return XHCI_RESET_UNAVAILABLE;

  xhci_info_t info;
  if (!xhci_probe(&info))
    return XHCI_RESET_UNAVAILABLE;

  if (info.capability_length < 0x20U || (info.capability_length & 3U))
    return XHCI_RESET_UNAVAILABLE;

  // Never reset a controller which is permitted
  // to perform PCIe bus-master transactions.
  uint16_t pci_command;

  if (!pcie_xhci_get_command(&pci_command))
    return XHCI_RESET_UNAVAILABLE;

  uint32_t base = info.capability_length;
  uintptr_t command_address = (uintptr_t)(XHCI_BASE + base + XHCI_USBCMD);
  result->command_before = xhci_read(base + XHCI_USBCMD);
  result->status_before = xhci_read(base + XHCI_USBSTS);
  // HCRST may only be initiated while halted.
  if (!(result->status_before & XHCI_STS_HALTED))
    return XHCI_RESET_NOT_HALTED;

  // Do not interfere with a running or already
  // resetting controller.
  if (result->command_before & (XHCI_CMD_RUN | XHCI_CMD_HCRST))
    return XHCI_RESET_ALREADY_ACTIVE;

  // Issue exactly one software host-controller reset.
  //
  // Preserve the other USBCMD bits. Hardware clears
  // HCRST when the reset operation completes.
  mmio_write(command_address, result->command_before | XHCI_CMD_HCRST);

  xhci_barrier();
  uint64_t started = timer_now_us();
  uint64_t deadline = started + XHCI_RESET_TIMEOUT_US;

  // First wait for HCRST to clear.
  do {
    result->command_after = xhci_read(base + XHCI_USBCMD);
    if (!(result->command_after & XHCI_CMD_HCRST))
      break;
    timer_delay_ms(1);
  } while (timer_now_us() < deadline);

  result->reset_elapsed_us = timer_now_us() - started;
  result->status_after = xhci_read(base + XHCI_USBSTS);
  if (result->command_after & XHCI_CMD_HCRST)
    return XHCI_RESET_TIMEOUT;

  // HCRST has cleared. The controller may still
  // be internally initialising, so now wait for
  // Controller Not Ready to clear.
  started = timer_now_us();
  deadline = started + XHCI_READY_TIMEOUT_US;

  do {
    result->status_after = xhci_read(base + XHCI_USBSTS);
    if (!(result->status_after & XHCI_STS_CNR))
      break;
    timer_delay_ms(1);
  } while (timer_now_us() < deadline);

  result->ready_elapsed_us = timer_now_us() - started;
  result->command_after = xhci_read(base + XHCI_USBCMD);
  if (result->status_after & XHCI_STS_CNR)
    return XHCI_RESET_READY_TIMEOUT;

  // Following reset, the controller should
  // remain halted until explicitly started.
  if (!(result->status_after & XHCI_STS_HALTED))
    return XHCI_RESET_NOT_HALTED;

  return XHCI_RESET_OK;
}

static void xhci_dma_cancel_handoff(xhci_dma_t *dma) {
  // Safe only before any DMA pointers have been
  // installed in the hardware registers.
  for (unsigned int i = 0; i < dma->scratchpad_count; i++) {
    if (dma->scratchpads[i].owner == DMA_OWNER_DEVICE)
      dma_end_device(&dma->scratchpads[i]);
  }

  dma_buffer_t *buffers[] = {
    &dma->scratchpad_array,
    &dma->dcbaa,
    &dma->erst,
    &dma->event_ring,
    &dma->command_ring
  };

  for (unsigned int i = 0;
      i < sizeof(buffers) / sizeof(buffers[0]); i++) {
    if (buffers[i]->owner == DMA_OWNER_DEVICE)
      dma_end_device(buffers[i]);
  }
}

static bool xhci_dma_handoff(xhci_dma_t *dma) {
  // Command ring and static pointer tables are
  // initially read by the device.
  if (!dma_begin_device(&dma->command_ring, DMA_TO_DEVICE))
    goto fail;

  // The event ring will be written by the device.
  if (!dma_begin_device(&dma->event_ring, DMA_FROM_DEVICE))
    goto fail;

  if (!dma_begin_device(&dma->erst, DMA_TO_DEVICE))
    goto fail;

  // The DCBAA initially contains pointers for the
  // device to read. Later device-context management
  // will require a more detailed ownership model.
  if (!dma_begin_device(&dma->dcbaa, DMA_TO_DEVICE))
    goto fail;
  if (dma->scratchpad_count != 0) {
    if (!dma_begin_device(
            &dma->scratchpad_array, DMA_TO_DEVICE))
      goto fail;
    for (unsigned int i = 0;
        i < dma->scratchpad_count; i++) {
      if (!dma_begin_device(
              &dma->scratchpads[i], DMA_BIDIRECTIONAL))
        goto fail;
    }
  }
  return true;

fail:
  xhci_dma_cancel_handoff(dma);
  return false;
}

xhci_configure_result_t xhci_configure(xhci_configure_info_t *result) {
  if (!result)
    return XHCI_CONFIGURE_UNAVAILABLE;

  *result = (xhci_configure_info_t){0};

  if (controller_configured)
    return XHCI_CONFIGURE_ALREADY;

  if (!pcie_xhci_ready() || !pcie_xhci_bar_valid())
    return XHCI_CONFIGURE_UNAVAILABLE;

  uint16_t pci_command;

  if (!pcie_xhci_get_command(&pci_command))
    return XHCI_CONFIGURE_UNAVAILABLE;

  // No controller DMA may be active.
  if (pci_command & PCI_CMD_BUS_MASTER)
    return XHCI_CONFIGURE_UNSAFE_STATE;

  xhci_info_t info;
  xhci_state_t state;

  if (!xhci_probe(&info) || !xhci_get_state(&state))
    return XHCI_CONFIGURE_UNAVAILABLE;

  // All OrgOS DMA bus pointers are above 4 GiB; AC64 is mandatory.
  if (!(state.hccparams1 & 1U) ||
      !(state.status & XHCI_STS_HALTED) ||
      (state.status & XHCI_STS_CNR) ||
      (state.command & (XHCI_CMD_RUN | XHCI_CMD_HCRST)) ||
      !(state.pagesize & 1U) ||
      info.max_interrupters == 0 ||
      info.max_slots < XHCI_MAX_DEVICES)
    return XHCI_CONFIGURE_UNSAFE_STATE;

  if (!xhci_dma_prepare(&controller_dma))
    return XHCI_CONFIGURE_ALLOCATION_FAILED;

  if (!xhci_dma_handoff(&controller_dma)) {
    xhci_dma_release(&controller_dma);
    return XHCI_CONFIGURE_DMA_FAILED;
  }

  // These addresses must remain valid until the
  // controller has been safely decommissioned.
  //
  // From this point onwards, even a failed
  // verification must not release the allocations.
  controller_configured = true;

  uint32_t op = info.capability_length;
  uint32_t intr = info.runtime_offset + XHCI_INTR0_OFFSET;

  // OrgOS currently polls the xHCI event ring.
  // Keep interrupter 0 disabled.
  xhci_write(intr + XHCI_IMAN, 0);

  // Device Context Base Address Array.
  xhci_write64(op + XHCI_DCBAAP_LO, controller_dma.dcbaa.bus);

  // Command Ring Control Register.
  // Bit 0 is the initial Ring Cycle State.
  xhci_write64(op + XHCI_CRCR_LO, controller_dma.command_ring.bus | 1ULL);

  // Enable the controller's advertised slot capacity.
  xhci_write(op + XHCI_CONFIG, info.max_slots);

  // Configure interrupter 0's event ring.
  //
  // One event-ring segment, 256 TRBs.
  // Initialise its table and dequeue pointer while
  // the controller is still halted.
  xhci_write(intr + XHCI_ERSTSZ, 1U);
  xhci_write64(intr + XHCI_ERSTBA_LO, controller_dma.erst.bus);
  xhci_write64(intr + XHCI_ERDP_LO, controller_dma.event_ring.bus);
  xhci_barrier();

  // Record the programmed bus addresses.
  result->command_ring = controller_dma.command_ring.bus;
  result->event_ring = controller_dma.event_ring.bus;
  result->erst = controller_dma.erst.bus;
  result->dcbaa = controller_dma.dcbaa.bus;
  result->scratchpad_array = controller_dma.scratchpad_array.bus;
  result->scratchpads = controller_dma.scratchpad_count;

  // Read back the operational registers.
  result->command = xhci_read(op + XHCI_USBCMD);
  result->status = xhci_read(op + XHCI_USBSTS);
  result->config = xhci_read(op + XHCI_CONFIG);
  result->crcr = xhci_read64(op + XHCI_CRCR_LO);
  result->dcbaap = xhci_read64(op + XHCI_DCBAAP_LO);

  // Read back interrupter 0.
  result->iman = xhci_read(intr + XHCI_IMAN);
  result->erstsz = xhci_read(intr + XHCI_ERSTSZ);
  result->erstba = xhci_read64(intr + XHCI_ERSTBA_LO);
  result->erdp = xhci_read64(intr + XHCI_ERDP_LO);

  // Some low register bits contain flags rather
  // than address bits. Compare pointer fields.
  // CRCR's command-ring pointer and Ring Cycle State
  // are write-only from software's perspective.
  // Reading those fields returns zero.
  //
  // CRR (bit 3) must remain clear while the command
  // ring is stopped. Verify that instead.
  if ((result->crcr & (1ULL << 3)) != 0 ||
      (result->dcbaap & ~0x3fULL) != controller_dma.dcbaa.bus ||
      (result->config & 0xffU) != info.max_slots ||
      (result->erstsz & 0xffffU) != 1U ||
      (result->erstba & ~0x3fULL) != controller_dma.erst.bus ||
      (result->erdp & ~0xfULL) != controller_dma.event_ring.bus ||
      (result->iman & (1U << 1)) != 0 ||
      !(result->status & XHCI_STS_HALTED) ||
      (result->status & XHCI_STS_CNR) ||
      (result->command & XHCI_CMD_RUN))
    return XHCI_CONFIGURE_VERIFY_FAILED;

  controller_state.verified = true;
  return XHCI_CONFIGURE_OK;
}

// Fetch once per operation, as before; callers retain their own failure status
// and ordering relative to DMA handoff, publication and completion ownership.
bool xhci_cache_get_page_geometry(cache_info_t *cache) {
  return cache_get_info(cache) && cache->data_line_size != 0U &&
      cache->data_line_size <= PAGE_SIZE &&
      (cache->data_line_size & (cache->data_line_size - 1U)) == 0U;
}

static bool xhci_command_link_cycle(unsigned int cycle) {
  xhci_trb_t *ring =
      (xhci_trb_t *)controller_dma.command_ring.virtual;

  xhci_trb_t *link = &ring[XHCI_RING_TRBS - 1U];

  // The Link TRB shares a cache line with the
  // preceding command TRBs. We only modify it
  // after the first completion of a new cycle.
  link->control =
      (link->control & ~XHCI_TRB_CYCLE) |
      (cycle ? XHCI_TRB_CYCLE : 0U);

  // Preserve this command-link path's existing nonzero/power-of-two check;
  // page-bounded transfer/context checks use xhci_cache_get_page_geometry().
  cache_info_t cache;
  if (!cache_get_info(&cache) ||
      cache.data_line_size == 0 ||
      (cache.data_line_size &
          (cache.data_line_size - 1U)))
    return false;

  uintptr_t address =
      (uintptr_t)link & ~(uintptr_t)(cache.data_line_size - 1U);

  return cache_clean((const void *)address,
      cache.data_line_size);
}

xhci_start_result_t xhci_start(xhci_start_info_t *result) {
  if (!result)
    return XHCI_START_UNAVAILABLE;

  *result = (xhci_start_info_t){0};

  if (controller_state.running)
    return XHCI_START_ALREADY_RUNNING;

  if (!controller_configured || !controller_state.verified)
    return XHCI_START_NOT_CONFIGURED;

  if (!pcie_xhci_ready() || !pcie_xhci_bar_valid())
    return XHCI_START_UNAVAILABLE;

  xhci_info_t info;
  if (!xhci_probe(&info))
    return XHCI_START_UNAVAILABLE;

  uint32_t op = info.capability_length;
  result->command_before = xhci_read(op + XHCI_USBCMD);
  result->status_before = xhci_read(op + XHCI_USBSTS);
  if (!pcie_xhci_get_command( &result->pci_command_before))
    return XHCI_START_UNAVAILABLE;

  // The controller must still be in the exact
  // halted state established by usb configure.
  if (!(result->status_before & XHCI_STS_HALTED) ||
      (result->status_before & XHCI_STS_CNR) ||
      (result->status_before & XHCI_STS_HOST_ERROR) ||
      (result->command_before & (XHCI_CMD_RUN | XHCI_CMD_HCRST)) ||
      (result->pci_command_before & PCI_CMD_BUS_MASTER))
    return XHCI_START_UNSAFE_STATE;

  // Verify the persistent configuration has not
  // disappeared since usb configure.
  if ((xhci_read64(op + XHCI_DCBAAP_LO) & ~0x3fULL) !=
          controller_dma.dcbaa.bus ||
      (xhci_read(op + XHCI_CONFIG) & 0xffU) != info.max_slots)
    return XHCI_START_UNSAFE_STATE;

  uint32_t intr = info.runtime_offset + XHCI_INTR0_OFFSET;
  if ((xhci_read(intr + XHCI_ERSTSZ) & 0xffffU) != 1U ||
      (xhci_read64(intr + XHCI_ERSTBA_LO) & ~0x3fULL) !=
          controller_dma.erst.bus ||
      (xhci_read64(intr + XHCI_ERDP_LO) & ~0xfULL) !=
          controller_dma.event_ring.bus ||
      (xhci_read(intr + XHCI_IMAN) & (1U << 1)))
    return XHCI_START_UNSAFE_STATE;

  // Check that the DMA buffers remain device-owned.
  if (controller_dma.command_ring.owner != DMA_OWNER_DEVICE ||
      controller_dma.event_ring.owner != DMA_OWNER_DEVICE ||
      controller_dma.erst.owner != DMA_OWNER_DEVICE ||
      controller_dma.dcbaa.owner != DMA_OWNER_DEVICE)
    return XHCI_START_UNSAFE_STATE;

  if (controller_dma.scratchpad_count != 0) {
    if (controller_dma.scratchpad_array.owner != DMA_OWNER_DEVICE)
      return XHCI_START_UNSAFE_STATE;

    for (unsigned int i = 0; i < controller_dma.scratchpad_count; i++) {
      if (controller_dma.scratchpads[i].owner != DMA_OWNER_DEVICE)
        return XHCI_START_UNSAFE_STATE;
    }
  }

  // Establish ordering before allowing the VL805
  // to access the prepared DMA memory.
  xhci_barrier();

  if (!pcie_xhci_enable_bus_master()) {
    // RS has not yet been asserted. Try to restore
    // the safe PCI state before reporting failure.
    pcie_xhci_disable_bus_master();
    pcie_xhci_get_command(&result->pci_command_after);
    return XHCI_START_PCI_FAILED;
  }

  // Bus mastering is now enabled, but the
  // controller is still halted.
  if (!pcie_xhci_get_command( &result->pci_command_after))
    return XHCI_START_PCI_FAILED;

  // Start the host controller. Keep interrupts
  // disabled; completion handling comes later.
  uint64_t started = timer_now_us();
  xhci_write(op + XHCI_USBCMD, result->command_before | XHCI_CMD_RUN);

  xhci_barrier();

  uint64_t deadline = started + XHCI_START_TIMEOUT_US;
  do {
    result->status_after = xhci_read(op + XHCI_USBSTS);
    if (result->status_after & XHCI_STS_HOST_ERROR)
      break;
    if (!(result->status_after & XHCI_STS_HALTED))
      break;
    timer_delay_ms(1);
  } while (timer_now_us() < deadline);

  result->elapsed_us = timer_now_us() - started;
  result->command_after = xhci_read(op + XHCI_USBCMD);

  // Capture the latest state before making
  // our final decision.
  result->status_after = xhci_read(op + XHCI_USBSTS);
  pcie_xhci_get_command(&result->pci_command_after);

  if (result->status_after & XHCI_STS_HOST_ERROR)
    return XHCI_START_CONTROLLER_ERROR;

  if ((result->status_after & XHCI_STS_HALTED) ||
      !(result->command_after & XHCI_CMD_RUN))
    return XHCI_START_TIMEOUT;

  controller_state.running = true;
  return XHCI_START_OK;
}

bool xhci_msi_test_set_enabled(bool enabled) {
  if (!controller_state.running || !controller_state.verified)
    return false;

  xhci_info_t info;

  if (!xhci_probe(&info))
    return false;

  uint32_t op = info.capability_length;
  uint32_t intr = info.runtime_offset + XHCI_INTR0_OFFSET;
  uint32_t command = xhci_read(op + XHCI_USBCMD);
  uint32_t iman = xhci_read(intr + XHCI_IMAN);

  if (enabled) {
    // Only arm a controller that is running,
    // with both interrupt enables initially clear.
    if (!(command & XHCI_CMD_RUN) || (command & XHCI_CMD_INTE) ||
        (iman & XHCI_IMAN_IE) || (iman & XHCI_IMAN_IP))
      return false;

    // The global enable and interrupter enable
    // must both be set to permit notifications.
    xhci_write(op + XHCI_USBCMD, command | XHCI_CMD_INTE);
    xhci_write(intr + XHCI_IMAN, XHCI_IMAN_IE);
  } else {
    // Stop interrupt generation before acknowledging
    // any residual interrupter-pending indication.
    xhci_write(intr + XHCI_IMAN, 0U);
    xhci_write(op + XHCI_USBCMD, command & ~XHCI_CMD_INTE);

    xhci_barrier();

    // IP is write-one-to-clear; IE remains zero.
    // This does not consume event-ring TRBs.
    xhci_write(intr + XHCI_IMAN, XHCI_IMAN_IP);
  }

  xhci_barrier();

  uint32_t command_after = xhci_read(op + XHCI_USBCMD);
  uint32_t iman_after = xhci_read(intr + XHCI_IMAN);
  return ((command_after & XHCI_CMD_INTE) != 0U) == enabled &&
      ((iman_after & XHCI_IMAN_IE) != 0U) == enabled;
}

static xhci_event_result_t xhci_event_poll(xhci_event_t *result) {
  if (!result || !controller_state.running || !controller_state.verified)
    return XHCI_EVENT_ERROR;

  *result = (xhci_event_t){0};

  if (controller_dma.event_ring.owner != DMA_OWNER_DEVICE)
    return XHCI_EVENT_ERROR;

  xhci_info_t info;
  if (!xhci_probe(&info))
    return XHCI_EVENT_ERROR;

  cache_info_t cache;
  if (!xhci_cache_get_page_geometry(&cache))
    return XHCI_EVENT_ERROR;

  xhci_trb_t *ring = (xhci_trb_t *)controller_dma.event_ring.virtual;
  xhci_trb_t *trb = &ring[event_index];

  size_t line = cache.data_line_size;
  uintptr_t address = (uintptr_t)trb & ~(uintptr_t)(line - 1U);
  if (!cache_invalidate((const void *)address, line))
    return XHCI_EVENT_ERROR;

  uint32_t control = trb->control;
  if ((control & XHCI_TRB_CYCLE) != event_cycle)
    return XHCI_EVENT_NONE;

  result->parameter = trb->parameter;
  result->status = trb->status;
  result->control = control;
  result->type = (uint8_t)((control >> XHCI_TRB_TYPE_SHIFT) & 0x3fU);
  result->completion_code = (uint8_t)(result->status >> 24);
  result->slot_id = (uint8_t)(control >> 24);

  // Port Status Change Events report the port in parameter[31:24].
  if (result->type == XHCI_TRB_PORT_STATUS_EVENT)
    result->port_id = (uint8_t)(result->parameter >> 24);

  event_index++;

  if (event_index == XHCI_RING_TRBS) {
    event_index = 0;
    event_cycle ^= 1U;
  }

  uint64_t next = controller_dma.event_ring.bus +
      (uint64_t)event_index * sizeof(xhci_trb_t);
  uint32_t intr = info.runtime_offset + XHCI_INTR0_OFFSET;

  // EHB is write-one-to-clear. The other ERDP reserved
  // bits remain zero because the ring is TRB-aligned.
  xhci_write64(intr + XHCI_ERDP_LO, next | (1ULL << 3));
  xhci_barrier();

  return XHCI_EVENT_READY;
}

static bool xhci_event_record(const xhci_event_t *event) {
  if (!event || event->type != XHCI_TRB_PORT_STATUS_EVENT)
    return false;

  event_stats.port_changes++;
  event_stats.last_port = event->port_id;
  event_stats.last_status = event->status;
  event_stats.last_control = event->control;

  return true;
}

bool xhci_event_get_stats(xhci_event_stats_t *stats) {
  if (!stats)
    return false;

  *stats = event_stats;
  stats->port_queue_depth = port_event_count;
  return true;
}

static bool xhci_port_event_enqueue(const xhci_event_t *event) {
  if (!event || port_event_count == XHCI_PORT_EVENT_QUEUE_CAPACITY) {
    event_stats.port_queue_overflows++;
    return false;
  }

  port_event_queue[port_event_count++] = *event;

  if (port_event_count > event_stats.port_queue_peak)
    event_stats.port_queue_peak = port_event_count;

  return true;
}

static bool xhci_port_event_take(uint8_t port, xhci_event_t *result) {
  if (!result || port == 0U)
    return false;

  for (unsigned int i = 0U; i < port_event_count; i++) {
    if (port_event_queue[i].port_id != port)
      continue;
    *result = port_event_queue[i];
    // Remove this event without disturbing the
    // arrival order of events for other ports.
    for (unsigned int j = i + 1U; j < port_event_count; j++)
      port_event_queue[j - 1U] = port_event_queue[j];
    port_event_count--;
    return true;
  }

  return false;
}

bool xhci_port_event_read(xhci_port_change_t *result) {
  if (!result || port_event_count == 0U)
    return false;

  xhci_event_t event = port_event_queue[0];

  for (unsigned int i = 1U; i < port_event_count; i++)
    port_event_queue[i - 1U] = port_event_queue[i];

  port_event_count--;

  *result = (xhci_port_change_t){
    .port = event.port_id,
    .completion_code = event.completion_code,
    .status = event.status,
    .control = event.control
  };

  return true;
}

static xhci_dispatch_result_t xhci_dispatch_unhandled(
    const xhci_event_t *event) {

  event_stats.unhandled_events++;
  event_stats.last_unhandled_parameter = event->parameter;
  event_stats.last_unhandled_status = event->status;
  event_stats.last_unhandled_control = event->control;

  controller_state.dispatch_fault = XHCI_DISPATCH_UNHANDLED;
  return controller_state.dispatch_fault;
}

bool xhci_event_latency_get_stats(xhci_event_latency_stats_t *stats) {
  if (!stats)
    return false;

  *stats = event_latency_stats;
  return true;
}

bool xhci_msi_get_state(xhci_msi_state_t *state) {
  if (!state || !controller_state.running || !controller_state.verified)
    return false;

  xhci_info_t info;
  if (!xhci_probe(&info))
    return false;

  uint32_t op = info.capability_length;
  uint32_t intr = info.runtime_offset + XHCI_INTR0_OFFSET;

  *state = (xhci_msi_state_t){
    .command = xhci_read(op + XHCI_USBCMD),
    .status = xhci_read(op + XHCI_USBSTS),
    .iman = xhci_read(intr + XHCI_IMAN),
    .erdp = xhci_read64(intr + XHCI_ERDP_LO)
  };

  return true;
}

static void xhci_event_latency_record(xhci_dispatch_origin_t origin) {
  switch (origin) {
    case XHCI_DISPATCH_FOREGROUND:
      event_latency_stats.foreground_events++;
      break;
    case XHCI_DISPATCH_SYNCHRONOUS:
      event_latency_stats.synchronous_events++;
      break;
    case XHCI_DISPATCH_PORT_WAIT:
      event_latency_stats.port_wait_events++;
      break;
  }

  // Only the first consumed event following a new
  // hardware MSI sequence contributes a timing sample.
  uint32_t sequence = irq_pcie_msi_hardware_count();

  if (sequence == event_latency_last_irq) {
    event_latency_stats.uncorrelated_events++;
    return;
  }

  uint64_t irq_time = irq_pcie_msi_last_time_us();
  uint64_t now = timer_now_us();

  // A new IRQ might arrive between reading the
  // sequence and timestamp. Discard that sample.
  if (sequence != irq_pcie_msi_hardware_count() ||
      irq_time == 0U || now < irq_time)
    return;

  event_latency_last_irq = sequence;

  uint64_t elapsed = now - irq_time;

  event_latency_stats.correlated_events++;
  event_latency_stats.latency_total_us += elapsed;

  if (elapsed > event_latency_stats.latency_max_us)
    event_latency_stats.latency_max_us = elapsed;

  switch (origin) {
    case XHCI_DISPATCH_FOREGROUND:
      event_latency_stats.foreground_samples++;
      event_latency_stats.foreground_latency_us += elapsed;
      break;
    case XHCI_DISPATCH_SYNCHRONOUS:
      event_latency_stats.synchronous_samples++;
      event_latency_stats.synchronous_latency_us += elapsed;
      break;
    case XHCI_DISPATCH_PORT_WAIT:
      event_latency_stats.port_wait_samples++;
      event_latency_stats.port_wait_latency_us += elapsed;
      break;
  }
}

static xhci_dispatch_result_t xhci_dispatch_one(
    xhci_dispatch_origin_t origin) {
  // Never consume further events after a fatal
  // dispatch error. Preserve the original fault.
  if (controller_state.dispatch_fault != XHCI_DISPATCH_NONE)
    return controller_state.dispatch_fault;

  xhci_event_t event;
  xhci_event_result_t status = xhci_event_poll(&event);

  if (status == XHCI_EVENT_NONE)
    return XHCI_DISPATCH_NONE;

  if (status == XHCI_EVENT_ERROR) {
    event_stats.read_errors++;
    controller_state.dispatch_fault = XHCI_DISPATCH_READ_ERROR;
    return controller_state.dispatch_fault;
  }

  // XHCI_EVENT_READY means the event TRB has been
  // consumed and ERDP has been advanced.
  //
  // Record the consumption before routing the event
  // to its registered owner.
  xhci_event_latency_record(origin);

  // Port events are recorded independently of
  // whichever transfer is currently waiting.
  if (event.type == XHCI_TRB_PORT_STATUS_EVENT) {
    if (!xhci_event_record(&event)) {
      event_stats.unsupported_events++;
      return xhci_dispatch_unhandled(&event);
    }

    // Preserve port notifications independently
    // of whichever operation is being serviced.
    if (!xhci_port_event_enqueue(&event))
      return xhci_dispatch_unhandled(&event);

    return XHCI_DISPATCH_OK;
  }

  // Only registered command or transfer completions
  // can currently be delivered to waiters.
  if (event.type != XHCI_TRB_COMMAND_EVENT &&
      event.type != XHCI_TRB_TRANSFER_EVENT) {
    event_stats.unsupported_events++;
    return xhci_dispatch_unhandled(&event);
  }

  // Resolve the hardware slot exactly once.
  // Command events belong to the controller,
  // rather than to an individual device.
  xhci_device_t *device = NULL;
  if (event.type == XHCI_TRB_TRANSFER_EVENT)
    device = xhci_device_by_slot(event.slot_id);

  xhci_route_target_t target = {0};
  if (device) target = xhci_completion_target(device);
  xhci_route_result_t routed = xhci_completion_deliver(
      &event, device ? &target : NULL);

  if (routed == XHCI_ROUTE_MATCHED || routed == XHCI_ROUTE_STOPPED) {

    if (event.type == XHCI_TRB_COMMAND_EVENT)
      event_stats.command_events++;
    else
      event_stats.transfer_events++;

    return XHCI_DISPATCH_OK;
  }

  if (routed == XHCI_ROUTE_DUPLICATE)
    event_stats.duplicate_events++;

  if (routed == XHCI_ROUTE_UNMATCHED)
    event_stats.unmatched_events++;

  // Invalid, duplicate and unmatched events all
  // preserve the existing controller-wide
  // fail-stop policy.
  return xhci_dispatch_unhandled(&event);
}

xhci_dispatch_result_t xhci_dispatch_wait_step(void) {
  xhci_dispatch_result_t status = xhci_dispatch_one(XHCI_DISPATCH_SYNCHRONOUS);
  // A synchronous controller operation may also
  // dispatch a completion for an active Bulk IN
  // receiver on any managed device.
  // Service completed receivers without recursively
  // entering the hardware event dispatcher.
  if (status == XHCI_DISPATCH_OK)
    event_stats.sync_in_services += xhci_bulk_in_service_completed();

  command_progress();
  xhci_control_service();
  return status;
}

static xhci_service_result_t service_result(xhci_service_result_t result) {
  command_progress();
  xhci_control_service();
  return result;
}

xhci_service_result_t xhci_service(unsigned int budget) {
  if (!controller_state.running || !controller_state.verified || budget == 0U)
    return XHCI_SERVICE_NOT_READY;

  event_stats.service_calls++;
  bool progressed = false;
  for (unsigned int i = 0U; i < budget; i++) {
    xhci_dispatch_result_t status = xhci_dispatch_one(XHCI_DISPATCH_FOREGROUND);

    if (status == XHCI_DISPATCH_READ_ERROR ||
        status == XHCI_DISPATCH_UNHANDLED) {
      event_stats.service_failures++;
      return service_result(XHCI_SERVICE_FAILED);
    }

    if (status == XHCI_DISPATCH_NONE)
      return service_result(progressed ? XHCI_SERVICE_PROGRESS : XHCI_SERVICE_IDLE);

    event_stats.service_events++;
    progressed = true;
  }

  return service_result(XHCI_SERVICE_PROGRESS);
}

xhci_port_event_result_t xhci_port_event_wait(
    uint8_t port, uint32_t timeout_ms) {

  if (!controller_state.running || !controller_state.verified || port == 0U)
    return XHCI_PORT_EVENT_UNAVAILABLE;

  xhci_info_t info;
  if (!xhci_probe(&info) || port > info.max_ports)
    return XHCI_PORT_EVENT_UNAVAILABLE;

  uint64_t started = timer_now_us();
  uint64_t timeout_us = (uint64_t)timeout_ms * 1000ULL;
  for (;;) {
    // A fatal dispatcher error takes precedence
    // even if port notifications remain queued.
    if (controller_state.dispatch_fault != XHCI_DISPATCH_NONE)
      return XHCI_PORT_EVENT_FAILED;

    xhci_event_t event;
    // Inspect queued events before reading any
    // further events from the hardware ring.
    if (xhci_port_event_take(port, &event)) {
      return event.completion_code == XHCI_COMPLETION_SUCCESS ?
          XHCI_PORT_EVENT_OK : XHCI_PORT_EVENT_FAILED;
    }

    if (timer_now_us() - started >= timeout_us)
      return XHCI_PORT_EVENT_TIMEOUT;

    xhci_dispatch_result_t status = xhci_dispatch_one(XHCI_DISPATCH_PORT_WAIT);
    if (status == XHCI_DISPATCH_READ_ERROR ||
        status == XHCI_DISPATCH_UNHANDLED)
      return XHCI_PORT_EVENT_FAILED;

    if (status == XHCI_DISPATCH_NONE)
      timer_delay_ms(1U);
  }
}

xhci_command_result_t xhci_command_start(const xhci_trb_t *command,
    xhci_command_ref_t *created, xhci_command_completion_t *result) {

  if (created) *created=(xhci_command_ref_t){0};
  if (result) *result=(xhci_command_completion_t){0};
  if (!command || !result || !created || last_command_operation==UINT64_MAX)
    return XHCI_COMMAND_UNAVAILABLE;

  if (!controller_state.running || !controller_state.verified)
    return XHCI_COMMAND_NOT_RUNNING;

  if (controller_state.command_outstanding || controller_state.command_ring_failed ||
      command_operation.reference.id || controller_state.dispatch_fault!=XHCI_DISPATCH_NONE)
    return XHCI_COMMAND_BUSY;

  if (!pcie_xhci_ready() || !pcie_xhci_bar_valid())
    return XHCI_COMMAND_UNAVAILABLE;

  xhci_info_t info;
  if (!xhci_probe(&info))
    return XHCI_COMMAND_UNAVAILABLE;

  uint32_t op = info.capability_length;
  uint32_t status = xhci_read(op + XHCI_USBSTS);
  uint32_t usbcmd = xhci_read(op + XHCI_USBCMD);
  uint16_t pci_command;
  if (!pcie_xhci_get_command(&pci_command) ||
      !(pci_command & PCI_CMD_BUS_MASTER) ||
      !(usbcmd & XHCI_CMD_RUN) ||
      (status & (XHCI_STS_HALTED | XHCI_STS_CNR | XHCI_STS_HOST_ERROR)))
    return XHCI_COMMAND_NOT_RUNNING;

  if (controller_dma.command_ring.owner != DMA_OWNER_DEVICE ||
      controller_dma.event_ring.owner != DMA_OWNER_DEVICE)
    return XHCI_COMMAND_UNAVAILABLE;

  // Validate the controller's cache-line geometry.
  cache_info_t cache;
  if (!xhci_cache_get_page_geometry(&cache))
    return XHCI_COMMAND_CACHE_ERROR;

  size_t line = cache.data_line_size;
  xhci_trb_t *commands = (xhci_trb_t *)controller_dma.command_ring.virtual;
  xhci_trb_t *trb = &commands[command_index];
  uint64_t command_address = controller_dma.command_ring.bus +
      (uint64_t)command_index * sizeof(xhci_trb_t);
  uintptr_t command_line = (uintptr_t)trb & ~(uintptr_t)(line - 1U);
  result->command_address = command_address;

  // Copy the caller's command into the ring.
  // The transport, not the caller, controls the cycle bit.
  trb->parameter = command->parameter;
  trb->status = command->status;
  trb->control = (command->control & ~XHCI_TRB_CYCLE) |
      (command_cycle ? XHCI_TRB_CYCLE : 0U);

  // Make the complete TRB visible before ringing the doorbell.
  if (!cache_clean((const void *)command_line, line))
    return XHCI_COMMAND_CACHE_ERROR;

  // Register before ringing the command doorbell.
  xhci_event_waiter_t *waiter = xhci_waiter_register(
      XHCI_TRB_COMMAND_EVENT, 0U, 0U, command_address);

  if (!waiter)
    return XHCI_COMMAND_BUSY;

  command_operation.reference=(xhci_command_ref_t){++last_command_operation};
  command_operation.info=(xhci_command_async_info_t){
      .state=XHCI_COMMAND_PENDING,.result=XHCI_COMMAND_OK,.completion=*result};
  command_operation.waiter=waiter;
  command_operation.operational=info.capability_length;
  controller_state.command_outstanding = true;
  command_operation.started=timer_now_us();
  // The exact persistent owner is installed before the doorbell. The
  // command and caller's output storage are no longer borrowed after start.
  xhci_write(info.doorbell_offset,0U);
  xhci_barrier();
  *created=command_operation.reference;
  return XHCI_COMMAND_OK;
}

static void command_failed(xhci_command_result_t result, bool uncertain) {
  controller_state.command_ring_failed=true;
  command_operation.info.result=result;
  command_operation.info.state=uncertain ? XHCI_COMMAND_UNCERTAIN :
      XHCI_COMMAND_TERMINAL_FAILED;
}
static void command_event(const xhci_event_t *event) {
  xhci_command_completion_t *r=&command_operation.info.completion;
  r->event_parameter=event->parameter;r->event_status=event->status;
  r->event_control=event->control;r->event_type=event->type;
  r->completion_code=event->completion_code;r->slot_id=event->slot_id;
  xhci_waiter_release(command_operation.waiter);
  command_operation.waiter=NULL;
  controller_state.command_outstanding=false;
}
static void command_progress(void) {
  xhci_command_async_info_t *async=&command_operation.info;
  xhci_event_waiter_t *waiter=command_operation.waiter;
  if (async->state==XHCI_COMMAND_UNCERTAIN) {
    if (waiter && waiter->active && waiter->completed) {
      // A late event resolves the original waiter, never the failed call
      // or producer position. The ring and original failure stay sticky.
      xhci_event_t event=waiter->event;
      command_event(&event);
      async->state=XHCI_COMMAND_TERMINAL_FAILED;
    }
    return;
  }
  if (async->state!=XHCI_COMMAND_PENDING) return;
  xhci_command_completion_t *r=&async->completion;
  r->elapsed_us=timer_now_us()-command_operation.started;
  r->controller_status=xhci_read(command_operation.operational+XHCI_USBSTS);
  if (controller_state.dispatch_fault!=XHCI_DISPATCH_NONE) {
    command_failed(controller_state.dispatch_fault==XHCI_DISPATCH_READ_ERROR ?
        XHCI_COMMAND_CACHE_ERROR:XHCI_COMMAND_BAD_EVENT,true);
    return;
  }
  if (!waiter || !waiter->active || !controller_state.running ||
      !controller_state.verified) {
    command_failed(XHCI_COMMAND_FAILED,true);
    return;
  }
  if (!waiter->completed) {
    if (r->controller_status & (XHCI_STS_HALTED|XHCI_STS_HOST_ERROR))
      command_failed(XHCI_COMMAND_FAILED,true);
    else if (r->elapsed_us>=XHCI_COMMAND_TIMEOUT_US)
      command_failed(XHCI_COMMAND_TIMEOUT,true);
    return;
  }
  xhci_event_t event=waiter->event;
  command_event(&event);
  if (event.completion_code!=XHCI_COMPLETION_SUCCESS) {
    command_failed(XHCI_COMMAND_FAILED,false);
    return;
  }
  if (command_index==0 && completed_commands &&
      !xhci_command_link_cycle(command_cycle)) {
    command_failed(XHCI_COMMAND_CACHE_ERROR,false);
    return;
  }
  if (++command_index==XHCI_RING_TRBS-1U) {
    command_index=0;command_cycle^=1U;
  }
  r->command_number=++completed_commands;
  async->state=XHCI_COMMAND_COMPLETE;
  async->result=XHCI_COMMAND_OK;
}
bool xhci_command_poll(xhci_command_ref_t operation,
    xhci_command_async_info_t *info) {
  if (!info) return false;
  *info=(xhci_command_async_info_t){0};
  if (!operation.id || operation.id!=command_operation.reference.id) return false;
  command_progress();
  *info=command_operation.info;
  return true;
}
bool xhci_command_reap(xhci_command_ref_t operation,
    xhci_command_async_info_t *info) {
  if (!info) return false;
  *info=(xhci_command_async_info_t){0};
  if (!operation.id || operation.id!=command_operation.reference.id ||
      command_operation.waiter ||
      (command_operation.info.state!=XHCI_COMMAND_COMPLETE &&
       command_operation.info.state!=XHCI_COMMAND_TERMINAL_FAILED)) return false;
  *info=command_operation.info;
  command_operation.reference=(xhci_command_ref_t){0};
  command_operation.info=(xhci_command_async_info_t){0};
  command_operation.started=0;command_operation.operational=0;
  return true;
}

xhci_command_result_t xhci_command_submit(const xhci_trb_t *command,
    xhci_command_completion_t *result) {
  if (!command || !result) return XHCI_COMMAND_UNAVAILABLE;
  xhci_command_ref_t operation;
  xhci_command_result_t started=xhci_command_start(command,&operation,result);
  if (started!=XHCI_COMMAND_OK) return started;
  for (;;) {
    xhci_dispatch_wait_step();
    xhci_command_async_info_t info;
    if (!xhci_command_poll(operation,&info)) return XHCI_COMMAND_FAILED;
    if (info.state==XHCI_COMMAND_PENDING) continue;
    *result=info.completion;
    if (info.state==XHCI_COMMAND_UNCERTAIN) return info.result;
    if (!xhci_command_reap(operation,&info)) return XHCI_COMMAND_FAILED;
    *result=info.completion;
    return info.result;
  }
}

#if (ORGOS_DEVELOPMENT)
xhci_noop_result_t xhci_noop(xhci_noop_info_t *result) {
  if (!result)
    return XHCI_NOOP_UNAVAILABLE;

  *result = (xhci_noop_info_t){0};

  xhci_trb_t command = {
    .parameter = 0,
    .status = 0,
    .control = XHCI_TRB_NOOP_CMD << XHCI_TRB_TYPE_SHIFT
  };

  xhci_command_completion_t completion;
  xhci_command_result_t status = xhci_command_submit(&command, &completion);

  // Preserve all existing diagnostic information.
  result->command_address = completion.command_address;
  result->event_parameter = completion.event_parameter;
  result->event_status = completion.event_status;
  result->event_control = completion.event_control;
  result->controller_status = completion.controller_status;
  result->completion_code = completion.completion_code;
  result->event_type = completion.event_type;
  result->elapsed_us = completion.elapsed_us;
  result->command_number = completion.command_number;
  switch (status) {
    case XHCI_COMMAND_OK:
      return XHCI_NOOP_OK;
    case XHCI_COMMAND_NOT_RUNNING:
      return XHCI_NOOP_NOT_RUNNING;
    case XHCI_COMMAND_BUSY:
      return XHCI_NOOP_ALREADY_SUBMITTED;
    case XHCI_COMMAND_UNAVAILABLE:
      return XHCI_NOOP_UNAVAILABLE;
    case XHCI_COMMAND_CACHE_ERROR:
      return XHCI_NOOP_CACHE_FAILED;
    case XHCI_COMMAND_TIMEOUT:
      return XHCI_NOOP_TIMEOUT;
    case XHCI_COMMAND_BAD_EVENT:
      return XHCI_NOOP_BAD_EVENT;
    case XHCI_COMMAND_FAILED:
      return XHCI_NOOP_COMMAND_FAILED;
  }

  return XHCI_NOOP_UNAVAILABLE;
}
#endif

uint32_t xhci_controller_dma_pages(void) {
  uint32_t pages = controller_dma.command_ring.pages +
      controller_dma.event_ring.pages + controller_dma.erst.pages +
      controller_dma.dcbaa.pages + controller_dma.scratchpad_array.pages;

  for (unsigned int i = 0U; i < XHCI_MAX_SCRATCHPADS; i++) {
    pages += controller_dma.scratchpads[i].pages;
  }

  return pages;
}

const xhci_controller_status_t *xhci_controller_status(void) {
  return &controller_state;
}

const dma_buffer_t *xhci_controller_dcbaa(void) {
  return &controller_dma.dcbaa;
}

void xhci_barrier(void) {
  xhci_io_barrier();
}

