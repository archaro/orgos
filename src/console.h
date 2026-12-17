#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "console_output.h"

void console_start(void);
bool console_poll(void);
// Read-only editor observations; guard bytes count modulo 2^32, separately
// from driver-level ring discards. Includes the recovery delimiter.
bool console_recovery_active(void);
uint32_t console_recovery_discards(void);
