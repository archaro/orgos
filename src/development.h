#pragma once
#include <stdbool.h>
#include "development_config.h"
#include "console_session.h"
#include "el0_context.h"
#include "application.build.h"

// Trusted fixed-procedure selection; never an implicit process/factory default.
static inline const application_t *development_application(void) {
  return application_catalogue_lookup(DEVELOPMENT_TEST_SELECTOR);
}

#if ORGOS_DEVELOPMENT
void development_prepare(void);
bool development_msi_boot_enabled(void);
process_result_t development_console_create(unsigned int slot,
    const application_t *application,
    process_ref_t *created);
void development_step(void);
// Fixed non-console procedures own deliberate exclusive entry, including
// after completion when retained intermediate state must not be resumed.
bool development_scheduler_enabled(void);
#else
static inline void development_prepare(void) { }
static inline bool development_msi_boot_enabled(void) { return true; }
static inline process_result_t development_console_create(unsigned int slot,
    const application_t *application,
    process_ref_t *created) {
  return el0_context_create_application(slot,application,created);
}
static inline void development_step(void) { }
static inline bool development_scheduler_enabled(void) { return true; }
#endif
