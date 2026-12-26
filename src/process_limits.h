#pragma once

// Configured process-table capacity, independent of application VA layout.
// Current endpoint masks, observation codecs and fixed pair tests require two.
#define PROCESS_CAPACITY 2
#define EL0_CONTEXT_COUNT PROCESS_CAPACITY
