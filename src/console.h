#pragma once

#include <stdint.h>
#include <stdbool.h>

void console_printf(const char *fmt, ...)
    __attribute__((format(printf, 1, 2)));
void console_start(void);
bool console_poll(void);
// Read-only editor observations; guard bytes count modulo 2^32, separately
// from driver-level ring discards. Includes the recovery delimiter.
bool console_recovery_active(void);
uint32_t console_recovery_discards(void);
void console_terminal_service(void); // Finite trusted diagnostic only.
void console_putc(char c);
void console_puts(const char *s);
void console_putu32(uint32_t value);
void console_putu64(uint64_t value);
void console_puthex(uint32_t value, unsigned int digits);
void console_puthex64(uint64_t value);
