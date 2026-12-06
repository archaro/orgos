#include <orgos/console.h>
#include <orgos/ipc.h>
#include <console_abi.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint64_t expected_operation;
static const void *expected_buffer;
static size_t expected_size;
static orgos_ipc_result_t response;
static unsigned char encoded[4];
static unsigned int calls;

orgos_ipc_result_t orgos_ipc_call(uint64_t endpoint, uint64_t operation,
    const void *request, size_t length, void *reply, size_t capacity) {
  calls++;
  assert(endpoint == IPC_ENDPOINT_CONSOLE && operation == expected_operation);
  if (operation == IPC_CONSOLE_READ) {
    assert(!request && !length && reply == expected_buffer &&
        capacity == expected_size);
    if (!response.status && response.length <= capacity && response.length)
      memset(reply, 0x80, response.length);
  } else {
    assert(request == expected_buffer && length == expected_size && reply &&
        capacity == IPC_CONSOLE_WRITE_REPLY_SIZE);
    // Ordinary errors intentionally leave the local reply uninitialised.
    if (!response.status)
      memcpy(reply, encoded, 4);
  }
  return response;
}

static void read_case(void *buffer, size_t capacity, int64_t status,
    size_t length, int64_t expected_status, size_t expected_count) {
  expected_operation = IPC_CONSOLE_READ;
  expected_buffer = buffer;
  expected_size = capacity;
  response = (orgos_ipc_result_t){status, length};
  unsigned int before = calls;
  orgos_console_result_t r = orgos_console_read(buffer, capacity);
  assert(calls == before + 1 && r.status == expected_status &&
      r.count == expected_count);
}

static void write_case(const void *buffer, size_t length, int64_t status,
    size_t reply_length, int64_t expected_status, size_t expected_count) {
  expected_operation = IPC_CONSOLE_WRITE;
  expected_buffer = buffer;
  expected_size = length;
  response = (orgos_ipc_result_t){status, reply_length};
  unsigned int before = calls;
  orgos_console_result_t r = orgos_console_write(buffer, length);
  assert(calls == before + 1 && r.status == expected_status &&
      r.count == expected_count);
}

int main(void) {
  unsigned char buffer[258];
  memset(buffer, 0xa5, sizeof(buffer));
  read_case(buffer + 1, 16, 0, 16, 0, 16);
  assert(buffer[0] == 0xa5 && buffer[17] == 0xa5);
  for (unsigned int i = 1; i <= 16; i++)
    assert(buffer[i] == 0x80);
  read_case(buffer + 1, 16, 0, 7, 0, 7);
  read_case(buffer + 1, 16, 0, 0, 0, 0);
  read_case(buffer + 1, 0, 0, 0, 0, 0); // Non-NULL ignored pointer retained.
  read_case(NULL, 0, SYSCALL_EACCES, 0, SYSCALL_EACCES, 0);
  read_case(NULL, 1, SYSCALL_EFAULT, 0, SYSCALL_EFAULT, 0);
  read_case(buffer, (UINT64_C(1) << 40) | 7, SYSCALL_EMSGSIZE, 0,
      SYSCALL_EMSGSIZE, 0);
  read_case(buffer, 16, 0, 17, SYSCALL_EINVAL, 0);
  read_case(buffer, 0, 0, 1, SYSCALL_EINVAL, 0);
  puts("Console API READ arguments/progress/errors/protocol checks: PASS");

  memset(encoded, 0, sizeof(encoded));
  write_case(buffer, 0, 0, 4, 0, 0);
  write_case(NULL, 0, SYSCALL_EACCES, 0, SYSCALL_EACCES, 0);
  write_case(buffer, 16, 0, 4, 0, 0);
  encoded[0] = 7;
  write_case(buffer, 7, 0, 4, 0, 7);
  write_case(buffer, 16, 0, 4, 0, 7);
  encoded[0] = 0; encoded[1] = 1; // Explicit wire bytes 00 01 00 00.
  write_case(buffer, 256, 0, 4, 0, 256);
  encoded[0] = 1; // 257 exceeds request length.
  write_case(buffer, 256, 0, 4, SYSCALL_EINVAL, 0);
  encoded[0] = encoded[1] = 0; encoded[3] = 0x80;
  write_case(buffer, 256, 0, 4, SYSCALL_EINVAL, 0);
  memset(encoded, 0xff, sizeof(encoded));
  write_case(buffer, 256, 0, 4, SYSCALL_EINVAL, 0);
  const size_t bad_lengths[] = {0, 3, 5, SIZE_MAX};
  for (unsigned int i = 0;
       i < sizeof(bad_lengths) / sizeof(bad_lengths[0]); i++)
    write_case(buffer, 16, 0, bad_lengths[i], SYSCALL_EINVAL, 0);
  const int64_t errors[] = {SYSCALL_EACCES, SYSCALL_EFAULT, SYSCALL_EMSGSIZE,
    SYSCALL_ENOBUFS, SYSCALL_EINVAL};
  for (unsigned int i = 0; i < sizeof(errors) / sizeof(errors[0]); i++)
    write_case(buffer, 16, errors[i], SIZE_MAX, errors[i], 0);
  write_case(buffer, (UINT64_C(1) << 40) | 3, SYSCALL_EMSGSIZE, 0,
      SYSCALL_EMSGSIZE, 0);
  puts("Console API WRITE one-call/decode/errors/protocol checks: PASS");
  return 0;
}
