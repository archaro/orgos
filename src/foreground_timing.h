#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "development_config.h"

// Fixed, foreground-only diagnostic. Nested rows overlap; do not sum them.
typedef enum {
  FOREGROUND_USB, FOREGROUND_RECLAIM, FOREGROUND_CONTROL,
  FOREGROUND_SESSION, FOREGROUND_SCHEDULE, FOREGROUND_DELAY,
  FOREGROUND_RESUME, FOREGROUND_DISPATCH, FOREGROUND_MMU,
  FOREGROUND_CREATE, FOREGROUND_DESTROY,
  FOREGROUND_ROOT, FOREGROUND_PROBE, FOREGROUND_CLAIM,
  FOREGROUND_TIMING_COUNT
} foreground_timing_stage_t;
typedef struct { uint64_t epoch, started; } foreground_timing_token_t;
typedef struct { uint64_t calls, total_us, max_us; } foreground_timing_row_t;
typedef struct {
  bool active;
  foreground_timing_row_t rows[FOREGROUND_TIMING_COUNT];
} foreground_timing_info_t;
#if ORGOS_DEVELOPMENT
foreground_timing_token_t foreground_timing_begin(void);
void foreground_timing_end(foreground_timing_stage_t stage,
    foreground_timing_token_t token);
void foreground_timing_start(void);
void foreground_timing_stop(void);
void foreground_timing_read(foreground_timing_info_t *info);
#else
static inline foreground_timing_token_t foreground_timing_begin(void) {
  return (foreground_timing_token_t){0};
}
static inline void foreground_timing_end(foreground_timing_stage_t stage,
    foreground_timing_token_t token) { (void)stage; (void)token; }
#endif
