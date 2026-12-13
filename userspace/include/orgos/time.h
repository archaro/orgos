#pragma once

#include <orgos/runtime.h>

typedef struct {
  orgos_status_t status;
  uint64_t microseconds; // Since timer_init(), modulo 2^64; zero on error.
} orgos_uptime_result_t;

// One IPC call, without terminal ownership or retries. Zero is valid on OK.
// An impossible successful reply length returns EINVAL/microseconds zero.
orgos_uptime_result_t orgos_get_uptime(void);
