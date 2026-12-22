#include "foreground_timing.h"
#include "timer.h"

static foreground_timing_info_t timing;
static uint64_t epoch;

foreground_timing_token_t foreground_timing_begin(void) {
  if (!timing.active) return (foreground_timing_token_t){0};
  return (foreground_timing_token_t){epoch, timer_now_us()};
}
void foreground_timing_end(foreground_timing_stage_t stage,
    foreground_timing_token_t token) {
  if (!timing.active || !token.epoch || token.epoch != epoch ||
      stage >= FOREGROUND_TIMING_COUNT) return;
  uint64_t elapsed = timer_now_us() - token.started;
  foreground_timing_row_t *row = &timing.rows[stage];
  row->calls++;
  row->total_us += elapsed;
  if (elapsed > row->max_us) row->max_us = elapsed;
}
void foreground_timing_start(void) {
  epoch++;
  if (!epoch) epoch++;
  timing = (foreground_timing_info_t){.active = true};
}
void foreground_timing_stop(void) { timing.active = false; }
void foreground_timing_read(foreground_timing_info_t *info) {
  if (info) *info = timing;
}
