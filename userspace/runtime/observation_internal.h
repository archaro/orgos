#pragma once

#include <orgos/observation.h>
#include <orgos/ipc.h>

void observation_put32(unsigned char *p, uint32_t n);
void observation_put64(unsigned char *p, uint64_t n);
orgos_observation_call_t observation_bad(void);
// Private bounded codec called only by named public observation clients.
orgos_observation_call_t observation_call(uint64_t endpoint,
    uint64_t operation, const unsigned char *request, size_t length,
    uint64_t *values, const uint64_t *limits, size_t fields,
    uint32_t allowed, uint32_t *result);
