#pragma once
#include <stdbool.h>
#include "development_config.h"

#if ORGOS_DEVELOPMENT
void development_prepare(void);
bool development_msi_boot_enabled(void);
void development_step(void);
bool development_blocks_recovery(void);
#else
static inline void development_prepare(void) { }
static inline bool development_msi_boot_enabled(void) { return true; }
static inline void development_step(void) { }
static inline bool development_blocks_recovery(void) { return false; }
#endif
