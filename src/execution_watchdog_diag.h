#pragma once
#include <stdbool.h>

// Fixed nontrapping development workload through APPLICATION execution.
// The linked diagnostic RX page supplies the code, not a modified app image.
// Used only by watchdog test; no arbitrary privileged execution operation.
bool el0_context_start_watchdog_fixture(unsigned int id);
void development_watchdog(unsigned int id);
