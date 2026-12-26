#pragma once
#include <stdbool.h>
#include "development_config.h"
#include "el0_context.h"

#if ORGOS_DEVELOPMENT
void development_prepare(void);
bool development_msi_boot_enabled(void);
bool development_console_autostart(void);
process_result_t development_console_create(unsigned int slot,
    process_ref_t *created);
void development_step(void);
#else
static inline void development_prepare(void) { }
static inline bool development_msi_boot_enabled(void) { return true; }
static inline bool development_console_autostart(void) { return false; }
static inline process_result_t development_console_create(unsigned int slot,
    process_ref_t *created) {
  return el0_context_create_application(slot,created);
}
static inline void development_step(void) { }
#endif
