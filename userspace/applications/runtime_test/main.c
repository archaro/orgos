// SPDX-License-Identifier: MIT
#include <orgos/syscall.h>

// Observable admission state; ordinary locals remain ordinary C objects.
static volatile unsigned int initialised = 37;
static volatile unsigned int zero;

struct local_state { unsigned int value, complement; };

__attribute__((noipa)) static int continued(struct local_state *local,
    unsigned int id) {
  if (orgos_nop() != SYSCALL_OK)
    return 104;
  if (initialised != 38U + id || zero != 73U + id ||
      local->value != 91U + id || local->complement != ~(91U + id))
    return 105;
  local->value += 7;
  return 0;
}

int main(void) {
  if (initialised != 37 || zero != 0)
    return 101;
  initialised++;
  zero = 73;
  if (orgos_nop() != SYSCALL_OK)
    return 102;
  orgos_context_result_t context = orgos_get_context_id();
  if (context.status != SYSCALL_OK || context.context_id > 1)
    return 103;
  unsigned int id = (unsigned int)context.context_id;
  initialised += id;
  zero += id;
  struct local_state local = {91U + id, ~(91U + id)};
  int status = continued(&local, id);
  if (status)
    return status;
  if (local.value != 98U + id || local.complement != ~(91U + id))
    return 106;
  if (id == 1)
    orgos_exit(-17);
  return 0;
}
