#pragma once
#include <stdbool.h>
#include "el0_context.h"

// Fixed exclusive procedures keep one entry until syscall/fault/fatal timeout.
process_result_t el0_context_create_fatal_application(unsigned int slot,
    const application_t *application, process_ref_t *created);

// Fixed nontrapping development workload through APPLICATION execution.
// The linked diagnostic RX page supplies the code, not a modified app image.
// Used only by watchdog test; no arbitrary privileged execution operation.
process_result_t el0_context_create_watchdog_fixture(unsigned int slot,
    const application_t *application,
    process_ref_t *created);
void development_watchdog(unsigned int id);

// Fixed protected APPLICATION entries, selected only by development boot.
process_result_t el0_context_create_console_fault_fixture(unsigned int slot,
    const application_t *application,
    process_ref_t *created);
process_result_t el0_context_create_console_completion_fixture(unsigned int slot,
    const application_t *application,
    process_ref_t *created);
