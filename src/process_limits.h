#pragma once

// Configured process-table capacity, independent of application VA layout.
// Static root/backing and diagnostic pair assumptions still require two.
#define PROCESS_CAPACITY 2
#define EL0_CONTEXT_COUNT PROCESS_CAPACITY
