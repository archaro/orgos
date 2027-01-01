#pragma once
#include <stdint.h>
#include "syscall_abi.h"

typedef enum { SLEEP_REACHED, SLEEP_FUTURE, SLEEP_AMBIGUOUS } sleep_deadline_t;
// Unsigned subtraction is intentionally modulo 2^64. Exactly half a clock
// cycle has no order; the upper half is interpreted as an expired deadline.
static inline sleep_deadline_t sleep_deadline(uint64_t now, uint64_t deadline) {
  uint64_t ahead=deadline-now;
  if (ahead==SYSCALL_SLEEP_MAX_US+1ULL) return SLEEP_AMBIGUOUS;
  return ahead && ahead<=SYSCALL_SLEEP_MAX_US ? SLEEP_FUTURE : SLEEP_REACHED;
}
