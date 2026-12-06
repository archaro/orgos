#pragma once
#include <stdbool.h>
#include <stdint.h>

bool application_console_prepare(unsigned int id, bool api);
// One genuine application entry and foreground service, without printing.
typedef enum { APP_CONSOLE_MORE, APP_CONSOLE_DONE, APP_CONSOLE_FAILED }
    application_console_step_t;
application_console_step_t application_console_step(unsigned int id,
    uint64_t instance);

// Closure-only workload policy. No ownership mutation or output here.
typedef enum {
  APP_TERM_MORE, APP_TERM_INPUT_PENDING, APP_TERM_VERIFIED,
  APP_TERM_DENIED_DONE, APP_TERM_EXITED, APP_TERM_FAULTED, APP_TERM_FAILED
} application_terminal_event_t;
bool application_terminal_prepare(unsigned int id, unsigned int mode);
application_terminal_event_t application_terminal_step(unsigned int id,
    uint64_t instance, bool pause_input);
unsigned int application_terminal_phase(unsigned int id);
