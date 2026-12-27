#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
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

// Common framing only. Endpoint-specific selectors, bounds and authority
// remain with each handler, in their existing error-precedence order.
typedef struct { uint32_t index; uint64_t identity; } obs_request_t;
static inline bool obs_request_parse(const unsigned char *request,size_t length,
    size_t expected,unsigned int kind,obs_request_t *decoded) {
  if (length!=expected || (expected && !request) ||
      (expected && kind!=4 && kind!=5 && obs_get32(request+4)) ||
      (kind==5 && obs_get64(request+8))) return false;
  *decoded=(obs_request_t){.index=expected ? obs_get32(request) : 0,
      .identity=kind==4 ? obs_get64(request) : kind==2 ? obs_get64(request+8) : 0};
  return true;
}
static inline bool obs_request_identity_valid(const unsigned char *request,
    unsigned int kind,unsigned int cables,obs_request_t decoded) {
  return !((kind==2 && !decoded.identity) || (kind==3 && !decoded.index) ||
      (kind==4 && !decoded.identity) ||
      (kind==5 && (!decoded.index || obs_get32(request+4)>=cables)));
}
static inline void obs_publish_checked(unsigned char *reply,size_t size,
    uint32_t result,const uint64_t *values,const uint64_t *limits) {
  if (result==OBS_PRESENT)
    for (size_t i=0;i<(size-8)/8;i++)
      if (values[i]>limits[i]) result=OBS_UNAVAILABLE;
  obs_publish(reply,size,result,values);
}
