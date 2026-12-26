#pragma once
#include <stdbool.h>
#include "process_ref.h"

// Fixed nontrapping development workload through APPLICATION execution.
// The linked diagnostic RX page supplies the code, not a modified app image.
// Used only by watchdog test; no arbitrary privileged execution operation.
bool el0_context_start_watchdog_fixture(process_ref_t expected,
    process_ref_t *created);
void development_watchdog(unsigned int id);

// Fixed protected APPLICATION entries, selected only by development boot.
bool el0_context_start_console_fault_fixture(process_ref_t expected,
    process_ref_t *created);
bool el0_context_start_console_completion_fixture(process_ref_t expected,
    process_ref_t *created);
