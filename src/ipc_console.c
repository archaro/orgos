// SPDX-License-Identifier: MIT
#include "ipc_internal.h"
#include "console_abi.h"
#include "syscall_abi.h"
#include "terminal.h"
#include "uart.h"

ipc_result_t ipc_console(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity) {
  if (!terminal_syscall_authorized(sender))
    return (ipc_result_t){SYSCALL_EACCES, 0};
  if (operation == IPC_CONSOLE_READ) {
    if (length)
      return (ipc_result_t){SYSCALL_EINVAL, 0};
    size_t count = 0;
    while (count < capacity && uart_try_getc(&reply[count]))
      count++;
    return (ipc_result_t){SYSCALL_OK, count};
  }
  if (operation == IPC_CONSOLE_WRITE) {
    if (capacity < IPC_CONSOLE_WRITE_REPLY_SIZE)
      return (ipc_result_t){SYSCALL_ENOBUFS, 0};
    uint32_t count = 0;
    while (count < length && uart_try_putc(request[count]))
      count++;
    for (unsigned int i = 0; i < IPC_CONSOLE_WRITE_REPLY_SIZE; i++)
      reply[i] = (unsigned char)((count >> (i * 8U)) & 0xffU);
    return (ipc_result_t){SYSCALL_OK, IPC_CONSOLE_WRITE_REPLY_SIZE};
  }
  return (ipc_result_t){SYSCALL_ENOSYS, 0};
}
