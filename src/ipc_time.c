#include "ipc_internal.h"
#include "time_abi.h"
#include "syscall_abi.h"
#include "el0_context.h"
#include "timer.h"

ipc_result_t ipc_time(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity) {
  (void)request;
  el0_context_info_t info;
  if (!el0_context_get_info(sender, &info) ||
      info.workload != EL0_WORKLOAD_APPLICATION || !info.instance ||
      info.state != EL0_CONTEXT_SYSCALL || info.kernel_failures ||
      !el0_context_syscall_owned(sender))
    return (ipc_result_t){SYSCALL_EACCES, 0};
  if (operation != IPC_TIME_GET_UPTIME)
    return (ipc_result_t){SYSCALL_ENOSYS, 0};
  if (length)
    return (ipc_result_t){SYSCALL_EINVAL, 0};
  if (capacity < IPC_TIME_UPTIME_REPLY_SIZE)
    return (ipc_result_t){SYSCALL_ENOBUFS, 0};
  uint64_t microseconds = timer_uptime_us();
  for (unsigned int i = 0; i < IPC_TIME_UPTIME_REPLY_SIZE; i++)
    reply[i] = (unsigned char)((microseconds >> (i * 8U)) & 0xffU);
  return (ipc_result_t){SYSCALL_OK, IPC_TIME_UPTIME_REPLY_SIZE};
}
