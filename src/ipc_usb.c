#include "ipc_internal.h"
#include "el0_context.h"
#include "usb_abi.h"
#include "syscall_abi.h"
#include "usb.h"
#include "ipc_usb_codec.h"
#include "observation_wire.h"
#include "application_authority.h"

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
  obs_put32(reply + IPC_USB_AUTO_ATTEMPTS_OFFSET, info.attempts);
  obs_put32(reply + IPC_USB_AUTO_SUCCESSES_OFFSET, info.successes);
  obs_put32(reply + IPC_USB_AUTO_FAILURES_OFFSET, info.failures);
  obs_put32(reply + IPC_USB_AUTO_LAST_RESULT_OFFSET,
      info.last_result_valid ? (uint32_t)code_usb_enum_result_t(info.last_result) : 0);
  return (ipc_result_t){SYSCALL_OK, IPC_USB_AUTO_STATUS_REPLY_SIZE};
}
