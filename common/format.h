// OrgOS formatter, independently compiled for kernel and applications.
#pragma once

#include <stdarg.h>
#include <stdbool.h>

typedef bool (*format_checked_putc_fn)(char c, void *context);
typedef void (*format_putc_fn)(char c, void *context);

// Numeric widths saturate at 256. Strings are valid NUL-terminated caller
// storage; output is synchronous and no pointer is retained. False stops
// immediately, including within padding or a conversion; an accepted prefix
// is not rolled back. NULL output/format returns false without output.
// The sink owns staging/limits and must propagate its output failures.
bool format_vprintf_checked(format_checked_putc_fn output, void *context,
    const char *fmt, va_list args);

// Existing trusted, infallible-sink interface. NULL output/format is a no-op.
void format_vprintf(format_putc_fn output, void *context,
    const char *fmt, va_list args);
