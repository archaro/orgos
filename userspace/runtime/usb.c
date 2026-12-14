#include <orgos/usb.h>
#include <orgos/ipc.h>

static uint32_t decode_u32(const unsigned char *bytes) {
  return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) |
      ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

orgos_status_t orgos_usb_set_auto_enabled(bool enabled) {
  unsigned char request = enabled ? 1 : 0;
  orgos_ipc_result_t r = orgos_ipc_call(IPC_ENDPOINT_USB,
      IPC_USB_SET_AUTO_ENABLED, &request,
      IPC_USB_SET_AUTO_ENABLED_REQUEST_SIZE, NULL, 0);
  if (r.status != SYSCALL_OK)
    return r.status;
  return r.length == 0 ? SYSCALL_OK : SYSCALL_EINVAL;
}

orgos_usb_auto_result_t orgos_usb_get_auto_status(void) {
  unsigned char reply[IPC_USB_AUTO_STATUS_REPLY_SIZE];
  orgos_ipc_result_t r = orgos_ipc_call(IPC_ENDPOINT_USB,
      IPC_USB_GET_AUTO_STATUS, NULL, 0, reply, sizeof(reply));
  if (r.status != SYSCALL_OK)
    return (orgos_usb_auto_result_t){.status = r.status};
  if (r.length != IPC_USB_AUTO_STATUS_REPLY_SIZE ||
      reply[IPC_USB_AUTO_ENABLED_OFFSET] > 1 ||
      reply[IPC_USB_AUTO_PENDING_OFFSET] > 1 ||
      reply[IPC_USB_AUTO_LAST_VALID_OFFSET] > 1 ||
      reply[IPC_USB_AUTO_RESERVED_OFFSET] != 0)
    return (orgos_usb_auto_result_t){.status = SYSCALL_EINVAL};
  uint32_t last = decode_u32(reply + IPC_USB_AUTO_LAST_RESULT_OFFSET);
  if (!reply[IPC_USB_AUTO_LAST_VALID_OFFSET] && last)
    return (orgos_usb_auto_result_t){.status = SYSCALL_EINVAL};
  return (orgos_usb_auto_result_t){.status = SYSCALL_OK, .info = {
    .enabled = reply[IPC_USB_AUTO_ENABLED_OFFSET] != 0,
    .pending = reply[IPC_USB_AUTO_PENDING_OFFSET] != 0,
    .last_result_valid = reply[IPC_USB_AUTO_LAST_VALID_OFFSET] != 0,
    .attempts = decode_u32(reply + IPC_USB_AUTO_ATTEMPTS_OFFSET),
    .successes = decode_u32(reply + IPC_USB_AUTO_SUCCESSES_OFFSET),
    .failures = decode_u32(reply + IPC_USB_AUTO_FAILURES_OFFSET),
    .last_result = last
  }};
}
