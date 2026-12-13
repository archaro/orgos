#include <orgos/time.h>
#include <orgos/ipc.h>
#include <time_abi.h>

orgos_uptime_result_t orgos_get_uptime(void) {
  unsigned char reply[IPC_TIME_UPTIME_REPLY_SIZE];
  orgos_ipc_result_t r = orgos_ipc_call(IPC_ENDPOINT_TIME,
      IPC_TIME_GET_UPTIME, NULL, 0, reply, sizeof(reply));
  if (r.status != SYSCALL_OK)
    return (orgos_uptime_result_t){r.status, 0};
  if (r.length != IPC_TIME_UPTIME_REPLY_SIZE)
    return (orgos_uptime_result_t){SYSCALL_EINVAL, 0};
  uint64_t microseconds = 0;
  for (unsigned int i = 0; i < IPC_TIME_UPTIME_REPLY_SIZE; i++)
    microseconds |= (uint64_t)reply[i] << (i * 8U);
  return (orgos_uptime_result_t){SYSCALL_OK, microseconds};
}
