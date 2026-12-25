#pragma once

#include <stdint.h>
#include <stddef.h>
#include "string.h"
#include "observation_abi.h"

static inline uint32_t obs_get32(const unsigned char *p) {
  uint32_t n = 0;
  for (unsigned int i = 0; i < 4; i++)
    n |= (uint32_t)p[i] << (8 * i);
  return n;
}

static inline uint64_t obs_get64(const unsigned char *p) {
  uint64_t n = 0;
  for (unsigned int i = 0; i < 8; i++)
    n |= (uint64_t)p[i] << (8 * i);
  return n;
}

static inline void obs_put32(unsigned char *p, uint32_t n) {
  for (unsigned int i = 0; i < 4; i++)
    p[i] = n >> (8 * i);
}

static inline void obs_put64(unsigned char *p, uint64_t n) {
  for (unsigned int i = 0; i < 8; i++)
    p[i] = n >> (8 * i);
}

static inline void obs_publish(unsigned char *reply, size_t size,
    uint32_t result, const uint64_t *values) {
  memset(reply, 0, size);
  obs_put64(reply, result);
  if (result == OBS_PRESENT)
    for (size_t i = 0; i < (size - 8) / 8; i++)
      obs_put64(reply + 8 + i * 8, values[i]);
}
