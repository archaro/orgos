// SPDX-License-Identifier: MIT
#pragma once
#include <stdbool.h>
#include <stdint.h>

bool application_console_prepare(unsigned int id);
// One genuine application entry and foreground service, without printing.
typedef enum { APP_CONSOLE_MORE, APP_CONSOLE_DONE, APP_CONSOLE_FAILED }
    application_console_step_t;
application_console_step_t application_console_step(unsigned int id,
    uint64_t instance);
