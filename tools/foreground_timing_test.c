#include <assert.h>
#include <stdio.h>
#include "foreground_timing.h"

static uint64_t now, reads;
uint64_t timer_now_us(void) { reads++; return now; }
int main(void) {
  foreground_timing_info_t info;
  foreground_timing_token_t old = foreground_timing_begin();
  foreground_timing_end(FOREGROUND_USB, old);
  assert(!reads);
  foreground_timing_start();
  foreground_timing_end(FOREGROUND_USB, old);
  old = foreground_timing_begin();
  now = 7;
  foreground_timing_end(FOREGROUND_USB, old);
  old = foreground_timing_begin();
  now = 10;
  foreground_timing_end(FOREGROUND_USB, old);
  foreground_timing_read(&info);
  assert(info.active && info.rows[FOREGROUND_USB].calls == 2);
  assert(info.rows[FOREGROUND_USB].total_us == 10);
  assert(info.rows[FOREGROUND_USB].max_us == 7);
  foreground_timing_stop();
  uint64_t before = reads;
  foreground_timing_end(FOREGROUND_USB, old);
  (void)foreground_timing_begin();
  assert(reads == before);
  foreground_timing_start();
  foreground_timing_end(FOREGROUND_USB, old);
  foreground_timing_read(&info);
  assert(!info.rows[FOREGROUND_USB].calls);
  // A measurement crossing start/reset or stop is discarded.
  foreground_timing_end(FOREGROUND_TIMING_COUNT,
      foreground_timing_begin());
  foreground_timing_read(&info);
  for (unsigned int i = 0; i < FOREGROUND_TIMING_COUNT; i++)
    assert(!info.rows[i].calls);
  puts("Foreground timing: inactive path/epoch/reset/accumulation PASS");
}
