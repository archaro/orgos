#pragma once
#include "system_abi.h"

// Trusted administrative-console boot policy. Each bit is a separate live
// instance-bound grant; this mask is observation, never service authority.
#define CONSOLE_BOOT_GRANTS 255U
#define CONSOLE_RESTART_DELAY_US 250000ULL
#define CONSOLE_RECOVERY_TIMEOUT_US 5000000ULL
#define CONSOLE_FAILURE_WINDOW_US 10000000ULL
#define CONSOLE_SHORT_RUN_US 1000000ULL
#define CONSOLE_FAILURE_LIMIT 3U
