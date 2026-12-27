#include "ipc_internal.h"
#include "el0_context.h"
#include "usb_abi.h"
#include "syscall_abi.h"
#include "usb.h"
#include "usb_enumerate.h"
#include "application_authority.h"

static uint32_t enumeration_result(uint32_t result) {
  switch (result) {
    case USB_ENUM_OK: return IPC_USB_ENUM_OK;
    case USB_ENUM_NOT_READY: return IPC_USB_ENUM_NOT_READY;
    case USB_ENUM_ALREADY_ATTEMPTED: return IPC_USB_ENUM_ALREADY_ATTEMPTED;
    case USB_ENUM_PORT_FAILED: return IPC_USB_ENUM_PORT_FAILED;
    case USB_ENUM_DEVICE_NOT_FOUND: return IPC_USB_ENUM_DEVICE_NOT_FOUND;
    case USB_ENUM_UNSUPPORTED_SPEED: return IPC_USB_ENUM_UNSUPPORTED_SPEED;
    case USB_ENUM_RESET_FAILED: return IPC_USB_ENUM_RESET_FAILED;
    case USB_ENUM_SLOT_FAILED: return IPC_USB_ENUM_SLOT_FAILED;
    case USB_ENUM_PREPARE_FAILED: return IPC_USB_ENUM_PREPARE_FAILED;
    case USB_ENUM_ADDRESS_FAILED: return IPC_USB_ENUM_ADDRESS_FAILED;
    case USB_ENUM_DESCRIPTOR_FAILED: return IPC_USB_ENUM_DESCRIPTOR_FAILED;
    case USB_ENUM_MPS_FAILED: return IPC_USB_ENUM_MPS_FAILED;
    case USB_ENUM_CONFIG_FAILED: return IPC_USB_ENUM_CONFIG_FAILED;
    case USB_ENUM_PARSE_FAILED: return IPC_USB_ENUM_PARSE_FAILED;
    case USB_ENUM_SET_CONFIG_FAILED: return IPC_USB_ENUM_SET_CONFIG_FAILED;
    case USB_ENUM_VERIFY_CONFIG_FAILED:
      return IPC_USB_ENUM_VERIFY_CONFIG_FAILED;
    case USB_ENUM_BULK_CONFIG_FAILED: return IPC_USB_ENUM_BULK_CONFIG_FAILED;
    case USB_ENUM_SET_INTERFACE_FAILED:
      return IPC_USB_ENUM_SET_INTERFACE_FAILED;
    case USB_ENUM_MIDI_QUIRK_FAILED: return IPC_USB_ENUM_MIDI_QUIRK_FAILED;
    case USB_ENUM_DEBOUNCE_FAILED: return IPC_USB_ENUM_DEBOUNCE_FAILED;
    default: return IPC_USB_ENUM_UNRECOGNIZED;
  }
}

static void encode_u32(unsigned char *bytes, uint32_t value) {
  for (unsigned int i = 0; i < 4; i++)
    bytes[i] = (unsigned char)((value >> (i * 8U)) & 0xffU);
}

ipc_result_t ipc_usb(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity) {
  if (!el0_context_application_claim(sender,NULL))
    return (ipc_result_t){SYSCALL_EACCES, 0};
  if (operation == IPC_USB_SET_AUTO_ENABLED) {
    if (!application_authority_authorized(APPLICATION_GRANT_USB_POLICY,sender))
      return (ipc_result_t){SYSCALL_EACCES, 0};
    if (length != IPC_USB_SET_AUTO_ENABLED_REQUEST_SIZE || request[0] > 1)
      return (ipc_result_t){SYSCALL_EINVAL, 0};
    usb_auto_enum_set_enabled(request[0] != 0);
    return (ipc_result_t){SYSCALL_OK, 0};
  }
  if (operation != IPC_USB_GET_AUTO_STATUS)
    return (ipc_result_t){SYSCALL_ENOSYS, 0};
  if (length)
    return (ipc_result_t){SYSCALL_EINVAL, 0};
  if (capacity < IPC_USB_AUTO_STATUS_REPLY_SIZE)
    return (ipc_result_t){SYSCALL_ENOBUFS, 0};
  usb_auto_enum_info_t info;
  if (!usb_auto_enum_get_info(&info))
    return (ipc_result_t){SYSCALL_ENOENT, 0};
  reply[IPC_USB_AUTO_ENABLED_OFFSET] = info.enabled ? 1 : 0;
  reply[IPC_USB_AUTO_PENDING_OFFSET] = info.pending ? 1 : 0;
  reply[IPC_USB_AUTO_LAST_VALID_OFFSET] = info.last_result_valid ? 1 : 0;
  reply[IPC_USB_AUTO_RESERVED_OFFSET] = 0;
  encode_u32(reply + IPC_USB_AUTO_ATTEMPTS_OFFSET, info.attempts);
  encode_u32(reply + IPC_USB_AUTO_SUCCESSES_OFFSET, info.successes);
  encode_u32(reply + IPC_USB_AUTO_FAILURES_OFFSET, info.failures);
  encode_u32(reply + IPC_USB_AUTO_LAST_RESULT_OFFSET,
      info.last_result_valid ? enumeration_result(info.last_result) : 0);
  return (ipc_result_t){SYSCALL_OK, IPC_USB_AUTO_STATUS_REPLY_SIZE};
}
