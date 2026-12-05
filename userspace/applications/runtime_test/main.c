// SPDX-License-Identifier: MIT
#include <orgos/syscall.h>
#include <orgos/ipc.h>
#include <string.h>

// Observable admission state; ordinary locals and IPC buffers stay ordinary C.
static volatile unsigned int initialised = 37;
static volatile unsigned int zero;
static const unsigned char request[16] = {
  0x80, 0x01, 0xff, 0x23, 0, 0x45, 0x67, 0x89,
  0xab, 0xcd, 0xef, 0x10, 0x32, 0x54, 0x76, 0x98
};
struct buffer { unsigned char left[3], bytes[16], right[5]; };
_Alignas(8) static struct buffer private;
struct local_state { unsigned int value, complement; };

static int guards(const struct buffer *buffer, unsigned char byte) {
  for (unsigned int i = 0; i < sizeof(buffer->left); i++)
    if (buffer->left[i] != byte)
      return 0;
  for (unsigned int i = 0; i < sizeof(buffer->right); i++)
    if (buffer->right[i] != byte)
      return 0;
  return 1;
}

// Separate production memory object, no builtins or LTO. These calls must run.
__attribute__((noipa)) static int memory_check(void) {
  _Alignas(8) struct buffer buffer;
  unsigned char expected[16];
  if (memset(&buffer, 0x1a5, sizeof(buffer)) != &buffer)
    return 107;
  for (unsigned int i = 0; i < sizeof(buffer); i++)
    if (((unsigned char *)&buffer)[i] != 0xa5)
      return 107;
  if (memcpy(buffer.bytes, request, sizeof(request)) != buffer.bytes ||
      memcmp(buffer.bytes, request, sizeof(request)) || !guards(&buffer, 0xa5))
    return 108;
  if (memmove(buffer.bytes + 3, buffer.bytes, 10) != buffer.bytes + 3)
    return 109;
  for (unsigned int i = 0; i < sizeof(request); i++)
    if (buffer.bytes[i] != request[i >= 3 && i < 13 ? i - 3 : i])
      return 109;
  if (!guards(&buffer, 0xa5))
    return 109;
  memcpy(expected, buffer.bytes, sizeof(expected));
  if (memmove(buffer.bytes, buffer.bytes + 2, 11) != buffer.bytes)
    return 110;
  for (unsigned int i = 0; i < sizeof(request); i++)
    if (buffer.bytes[i] != expected[i < 11 ? i + 2 : i])
      return 110;
  if (!guards(&buffer, 0xa5))
    return 110;
  if (memcmp(request, request + 1, 1) <= 0 ||
      memcmp(request + 1, request, 1) >= 0 ||
      memcmp(request + 2, request, 1) <= 0)
    return 111;
  memcpy(expected, buffer.bytes, sizeof(expected));
  if (memset(buffer.bytes + 1, -1, 0) != buffer.bytes + 1 ||
      memcpy(buffer.bytes + 1, request + 1, 0) != buffer.bytes + 1 ||
      memmove(buffer.bytes + 2, buffer.bytes + 1, 0) != buffer.bytes + 2 ||
      memcmp(buffer.bytes + 1, request + 1, 0) != 0 ||
      memcmp(buffer.bytes, expected, sizeof(expected)) || !guards(&buffer, 0xa5))
    return 112;
  return 0;
}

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

static int reply_ok(const struct buffer *buffer, unsigned char guard,
    unsigned int id) {
  if (!guards(buffer, guard))
    return 0;
  for (unsigned int i = 0; i < sizeof(request); i++)
    if (buffer->bytes[i] != (unsigned char)(request[i] ^ (id ? 0x5a : 0xa5)))
      return 0;
  return 1;
}

__attribute__((noipa)) static int exchange(unsigned int id) {
  _Alignas(8) struct buffer local;
  memset(&private, 0xa5, sizeof(private));
  memset(&local, 0x5a, sizeof(local));
  orgos_ipc_result_t r = orgos_ipc_call(IPC_ENDPOINT_ECHO, IPC_ECHO,
      request, sizeof(request), private.bytes, sizeof(private.bytes));
  if (r.status != SYSCALL_OK || r.length != sizeof(request))
    return 113;
  if (memcmp(private.bytes, request, sizeof(request)) ||
      !guards(&private, 0xa5) || !guards(&local, 0x5a))
    return 114;
  for (unsigned int i = 0; i < sizeof(local.bytes); i++)
    if (local.bytes[i] != 0x5a)
      return 114;
  for (unsigned int i = 0; i < sizeof(request); i++)
    private.bytes[i] ^= id ? 0x5a : 0xa5;
  r = orgos_ipc_call(IPC_ENDPOINT_ECHO, IPC_ECHO, private.bytes,
      sizeof(private.bytes), local.bytes, sizeof(local.bytes));
  if (r.status != SYSCALL_OK || r.length != sizeof(request))
    return 115;
  if (!reply_ok(&private, 0xa5, id) || !reply_ok(&local, 0x5a, id))
    return 116;
  r = orgos_ipc_call(IPC_ENDPOINT_ECHO, UINT64_MAX, local.bytes,
      sizeof(local.bytes), private.bytes, sizeof(private.bytes));
  if (r.status != SYSCALL_ENOSYS || r.length != 0)
    return 117;
  if (!reply_ok(&private, 0xa5, id) || !reply_ok(&local, 0x5a, id))
    return 118;
  r = orgos_ipc_call(IPC_ENDPOINT_ECHO, IPC_ECHO, local.bytes, 0,
      private.bytes, 0); // Ignored non-NULL pointers must transmit VA zero.
  if (r.status != SYSCALL_OK || r.length != 0)
    return 119;
  if (!reply_ok(&private, 0xa5, id) || !reply_ok(&local, 0x5a, id))
    return 120;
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
  status = memory_check();
  if (status)
    return status;
  status = exchange(id);
  if (status)
    return status;
  if (initialised != 38U + id || zero != 73U + id ||
      local.value != 98U + id || local.complement != ~(91U + id))
    return 121;
  if (id == 1)
    orgos_exit(0);
  return -23;
}
