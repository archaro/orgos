#include "ipc_internal.h"
#include "ipc_abi.h"
#include "syscall_abi.h"
#include "string.h"

ipc_result_t ipc_echo(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity) {
  (void)sender; // Authority has already been evaluated by the endpoint table.
  if (operation != IPC_ECHO)
    return (ipc_result_t){SYSCALL_ENOSYS, 0};
  if (length > capacity)
    return (ipc_result_t){SYSCALL_ENOBUFS, 0};
  if (length)
    memcpy(reply, request, length);
  return (ipc_result_t){SYSCALL_OK, length};
}
