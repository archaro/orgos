#include <orgos/syscall.h>
#include <orgos/ipc.h>
#include <string.h>

// Small example for inspecting ordinary C startup, suspension and IPC.
static const unsigned char message[] = "OrgOS";
static unsigned char reply[sizeof(message)];

int main(void) {
  if (orgos_nop() != SYSCALL_OK)
    return 1;
  orgos_context_result_t context = orgos_get_context_id();
  if (context.status != SYSCALL_OK)
    return 2;
  orgos_ipc_result_t result = orgos_ipc_call(IPC_ENDPOINT_ECHO, IPC_ECHO,
      message, sizeof(message), reply, sizeof(reply));
  if (result.status != SYSCALL_OK || result.length != sizeof(message) ||
      memcmp(message, reply, sizeof(message)))
    return 3;
  return 0;
}
