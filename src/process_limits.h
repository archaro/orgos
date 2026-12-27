#pragma once

// Configured runtime process capacity, independent of image catalogue,
// hierarchy geometry, legacy static roots and domain resource pools.
// Native regressions override this same contract with another capacity.
#ifndef PROCESS_CAPACITY
#define PROCESS_CAPACITY 4
#endif
#if PROCESS_CAPACITY < 1
#error Process capacity must be positive
#endif
#define EL0_CONTEXT_COUNT PROCESS_CAPACITY
