#pragma once

#include <stdbool.h>

// Trusted foreground callers only. Service one pending request in idle
// kernel mappings, then return without re-entering EL0. A bad operation
// is a completed ABI error, not a false return from this interface.
bool syscall_service(unsigned int id);

// One explicit bounded entry followed by service if it trapped svc #0.
// A subsequent invocation lets EL0 observe the result. No scheduling loop.
// Existing pending requests must be serviced before this can resume them.
bool syscall_resume(unsigned int id);
