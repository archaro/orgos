#pragma once
#include <stdbool.h>
#include "development_config.h"
#include "el0_context.h"

#if ORGOS_DEVELOPMENT
void development_prepare(void);
bool development_msi_boot_enabled(void);
bool development_console_autostart(void);
bool development_console_start(unsigned int id);
void development_step(void);
bool development_blocks_recovery(void);
#else
static inline void development_prepare(void) { }
static inline bool development_msi_boot_enabled(void) { return true; }
static inline bool development_console_autostart(void) { return false; }
static inline bool development_console_start(unsigned int id) {
  return el0_context_start_application(id);
}
static inline void development_step(void) { }
static inline bool development_blocks_recovery(void) { return false; }
#endif
