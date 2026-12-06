#include <orgos/console.h>
#include <orgos/ipc.h>
#include <console_abi.h>

orgos_console_result_t orgos_console_read(void *buffer, size_t capacity) {
  orgos_ipc_result_t r = orgos_ipc_call(IPC_ENDPOINT_CONSOLE,
      IPC_CONSOLE_READ, NULL, 0, buffer, capacity);
  if (r.status != SYSCALL_OK)
    return (orgos_console_result_t){r.status, 0};
  if (r.length > capacity)
    return (orgos_console_result_t){SYSCALL_EINVAL, 0};
  return (orgos_console_result_t){SYSCALL_OK, r.length};
}

orgos_console_result_t orgos_console_write(const void *buffer, size_t length) {
  unsigned char reply[IPC_CONSOLE_WRITE_REPLY_SIZE];
  orgos_ipc_result_t r = orgos_ipc_call(IPC_ENDPOINT_CONSOLE,
      IPC_CONSOLE_WRITE, buffer, length, reply, sizeof(reply));
  if (r.status != SYSCALL_OK)
    return (orgos_console_result_t){r.status, 0};
  if (r.length != IPC_CONSOLE_WRITE_REPLY_SIZE)
    return (orgos_console_result_t){SYSCALL_EINVAL, 0};
  uint32_t count = (uint32_t)reply[0] | ((uint32_t)reply[1] << 8) |
      ((uint32_t)reply[2] << 16) | ((uint32_t)reply[3] << 24);
  if (count > length)
    return (orgos_console_result_t){SYSCALL_EINVAL, 0};
  return (orgos_console_result_t){SYSCALL_OK, count};
}
