#include "observation_internal.h"

static uint64_t get64(const unsigned char *p) {
  uint64_t n = 0;
  for (unsigned int i = 0; i < 8; i++)
    n |= (uint64_t)p[i] << (8 * i);
  return n;
}

void observation_put32(unsigned char *p, uint32_t n) {
  for (unsigned int i = 0; i < 4; i++)
    p[i] = n >> (8 * i);
}

void observation_put64(unsigned char *p, uint64_t n) {
  for (unsigned int i = 0; i < 8; i++)
    p[i] = n >> (8 * i);
}

orgos_observation_call_t observation_bad(void) {
  return (orgos_observation_call_t){SYSCALL_EINVAL, true};
}

orgos_observation_call_t observation_call(uint64_t endpoint,
    uint64_t operation, const unsigned char *request, size_t length,
    uint64_t *values, const uint64_t *limits, size_t fields,
    uint32_t allowed, uint32_t *result) {
  unsigned char reply[256];
  if (fields > OBS_MAX_FIELDS)
    return observation_bad();
  size_t size = 8 + fields * 8;
  orgos_ipc_result_t call = orgos_ipc_call(endpoint, operation,
      request, length, reply, size);
  if (call.status > SYSCALL_OK || call.status < SYSCALL_ENOBUFS ||
      (call.status && call.length) || (!call.status && call.length != size))
    return observation_bad();
  if (call.status)
    return (orgos_observation_call_t){call.status, false};
  // Reading eight bytes also rejects the reserved high u32.
  uint64_t header = get64(reply);
  if (header > OBS_LOST || !(allowed & (1U << header)))
    return observation_bad();
  for (size_t i = 0; i < fields; i++) {
    uint64_t n = get64(reply + 8 + i * 8);
    if ((header != OBS_PRESENT && n) || n > limits[i])
      return observation_bad();
    values[i] = n;
  }
  *result = (uint32_t)header;
  return (orgos_observation_call_t){SYSCALL_OK, false};
}
