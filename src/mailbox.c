#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "timer.h"
#include "mmio.h"
#include "cache.h"
#include "mailbox.h"
#include "kernel_address.h"

#define MAILBOX_BASE    (MMIO_BASE + 0x0000b880UL)

#define MAILBOX_READ    (MAILBOX_BASE + 0x00)
#define MAILBOX_STATUS  (MAILBOX_BASE + 0x18)
#define MAILBOX_WRITE   (MAILBOX_BASE + 0x20)

#define MAILBOX_FULL    (1U << 31)
#define MAILBOX_EMPTY   (1U << 30)

#define MAILBOX_CHANNEL_PROPERTY 8U
#define MAILBOX_TAG_GET_BOARD_REVISION 0x00010002U
#define MAILBOX_TAG_GET_CLOCK    0x00030002U
#define MAILBOX_TAG_GET_ARM_MEMORY 0x00010005U
#define MAILBOX_TAG_NOTIFY_XHCI_RESET 0x00030058U

#define MAILBOX_DEFAULT_TIMEOUT_US 1000000ULL
#define MAILBOX_XHCI_TIMEOUT_US   10000000ULL

// Firmware property mailbox buffer.
// The Cortex-A72 reports 64-byte D-cache lines.
// Reserve one complete, individually aligned line,
// preventing cache maintenance from touching
// unrelated kernel variables.
// Although storage occupies 64 bytes, our current
// property messages use only 28 or 32 bytes.
#define MAILBOX_BUFFER_BYTES 64U
static volatile uint32_t message[MAILBOX_BUFFER_BYTES / 4U]
    __attribute__((aligned(64)));
static bool mailbox_poisoned;

// Construct only while the CPU owns the buffer. In particular, check
// poisoning before the first store, not just when submitting the request:
// a previous timed-out request may still be accessing this same memory.
static bool mailbox_prepare(uint32_t tag, uint32_t value_bytes,
    uint32_t argument) {
  if (mailbox_poisoned)
    return false;

  // Five header words, one/two value words, then the terminating zero tag.
  message[0] = 6U * sizeof(uint32_t) + value_bytes;
  message[1] = 0;
  message[2] = tag;
  message[3] = value_bytes;
  message[4] = 0;
  message[5] = argument;
  message[6] = 0;
  message[7] = 0;
  return true;
}

static bool mailbox_response_valid(uint32_t tag, uint32_t value_bytes) {
  return message[2] == tag && message[3] >= value_bytes &&
      message[4] == (0x80000000U | value_bytes);
}

// Check that cache maintenance cannot affect
// memory outside our dedicated mailbox buffer.
static bool mailbox_cache_layout_valid(void) {
  cache_info_t info;

  if (!cache_get_info(&info))
    return false;

  return info.data_line_size != 0 &&
      info.data_line_size <= MAILBOX_BUFFER_BYTES &&
      MAILBOX_BUFFER_BYTES % info.data_line_size == 0;
}

// Transfer ownership of the buffer from the
// CPU to the firmware.
// Clean and invalidate rather than merely clean:
// the CPU must not retain dirty data that could
// subsequently overwrite the firmware's response.
static bool mailbox_release_to_firmware(void) {
  if (!mailbox_cache_layout_valid())
    return false;

  // Boot normally has caches enabled under the provisional upper map.
  // Keep the no-cache case valid without issuing unnecessary maintenance.
  uint64_t sctlr;
  __asm__ volatile( "mrs %0, sctlr_el1" : "=r"(sctlr));

  if (sctlr & (1ULL << 2)) {
    if (!cache_clean_invalidate((const void *)(uintptr_t)message, sizeof(message)))
      return false;
  }

  __asm__ volatile("dsb sy" ::: "memory");
  return true;
}

// Return ownership to the CPU after receiving
// the firmware's completion notification.
// Invalidate before examining any response fields.
static bool mailbox_acquire_from_firmware(void) {
  uint64_t sctlr;
  __asm__ volatile("mrs %0, sctlr_el1" : "=r"(sctlr));

  if (sctlr & (1ULL << 2)) {
    if (!cache_invalidate((const void *)(uintptr_t)message, sizeof(message)))
      return false;
  }
  __asm__ volatile("dsb sy" ::: "memory");
  return true;
}

static mailbox_result_t mailbox_call(
    mailbox_diagnostic_t *diagnostic, uint64_t timeout_us) {

  if (diagnostic)
    *diagnostic = (mailbox_diagnostic_t){0};

  if (mailbox_poisoned)
    return MAILBOX_RESULT_UNAVAILABLE;

  paddr_t address;
  if (!kernel_pointer_physical((const void *)(uintptr_t)message,
                               sizeof(message), &address))
    return MAILBOX_RESULT_UNAVAILABLE;
  if ((address & 0x0fU) || address > UINT32_MAX)
    return MAILBOX_RESULT_UNAVAILABLE;

  uint32_t request = (uint32_t)address | MAILBOX_CHANNEL_PROPERTY;
  if (!mailbox_release_to_firmware())
    return MAILBOX_RESULT_CACHE_ERROR;

  uint64_t started = timer_now_us();
  while (mmio_read(MAILBOX_STATUS) & MAILBOX_FULL) {
    if (timer_now_us() - started >= timeout_us)
      return MAILBOX_RESULT_WRITE_TIMEOUT;
  }
  mmio_write(MAILBOX_WRITE, request);
  started = timer_now_us();
  while (timer_now_us() - started < timeout_us) {
    if (mmio_read(MAILBOX_STATUS) & MAILBOX_EMPTY)
      continue;
    uint32_t response = mmio_read(MAILBOX_READ);
    if (response != request)
      continue;
    if (!mailbox_acquire_from_firmware()) {
      mailbox_poisoned = true;
      return MAILBOX_RESULT_CACHE_ERROR;
    }
    if (diagnostic) {
      diagnostic->response_received = true;
      diagnostic->response_code = message[1];
      diagnostic->tag = message[2];
      diagnostic->tag_length = message[4];
    }
    if (message[1] != 0x80000000U)
      return MAILBOX_RESULT_FIRMWARE_ERROR;
    return MAILBOX_RESULT_OK;
  }
  // The firmware may still be using the buffer.
  // Do not permit another request to overwrite it.
  mailbox_poisoned = true;
  return MAILBOX_RESULT_READ_TIMEOUT;
}

// Retrieve the board revision from Raspberry Pi firmware.
bool mailbox_get_board_revision(uint32_t *revision) {
  if (!revision || !mailbox_prepare(MAILBOX_TAG_GET_BOARD_REVISION, 4U, 0))
    return false;

  if (mailbox_call(NULL, MAILBOX_DEFAULT_TIMEOUT_US) != MAILBOX_RESULT_OK ||
      !mailbox_response_valid(MAILBOX_TAG_GET_BOARD_REVISION, 4U))
    return false;

  *revision = message[5];
  return true;
}


bool mailbox_get_clock_rate(uint32_t clock_id, uint32_t *rate) {
  if (!rate || !mailbox_prepare(MAILBOX_TAG_GET_CLOCK, 8U, clock_id))
    return false;

  if (mailbox_call(NULL, MAILBOX_DEFAULT_TIMEOUT_US) != MAILBOX_RESULT_OK ||
      !mailbox_response_valid(MAILBOX_TAG_GET_CLOCK, 8U) ||
      message[5] != clock_id || message[6] == 0)
    return false;

  *rate = message[6];

  return true;
}

// Reports firmware-assigned ARM memory, not necessarily every usable or
// unreserved RAM page. Both returned values are 32-bit property words.
bool mailbox_get_arm_memory(uint32_t *base, uint32_t *size) {
  if (!base || !size || !mailbox_prepare(MAILBOX_TAG_GET_ARM_MEMORY, 8U, 0))
    return false;

  if (mailbox_call(NULL, MAILBOX_DEFAULT_TIMEOUT_US) != MAILBOX_RESULT_OK ||
      !mailbox_response_valid(MAILBOX_TAG_GET_ARM_MEMORY, 8U) ||
      message[6] == 0)
    return false;

  *base = message[5];
  *size = message[6];

  return true;
}

bool mailbox_notify_xhci_reset(uint32_t device_address,
    mailbox_diagnostic_t *diagnostic) {

  if (!diagnostic)
    return false;

  *diagnostic = (mailbox_diagnostic_t){0};

  if (!mailbox_prepare(MAILBOX_TAG_NOTIFY_XHCI_RESET, 4U, device_address)) {
    diagnostic->result = MAILBOX_RESULT_UNAVAILABLE;
    return false;
  }

  mailbox_result_t result = mailbox_call(diagnostic, MAILBOX_XHCI_TIMEOUT_US);
  diagnostic->result = result;

  if (result != MAILBOX_RESULT_OK)
    return false;

  if (diagnostic->tag != MAILBOX_TAG_NOTIFY_XHCI_RESET) {
    diagnostic->result = MAILBOX_RESULT_BAD_TAG;
    return false;
  }

  // A successful property response has bit 31 set.
  // The returned length may be zero for this tag.
  if (!(diagnostic->tag_length & 0x80000000U) ||
      (diagnostic->tag_length & 0x7fffffffU) > 4U) {
    diagnostic->result = MAILBOX_RESULT_BAD_RESPONSE;
    return false;
  }

  return true;
}
