#pragma once
#include <stdbool.h>
#include <stdint.h>

// Core-0 EL1 non-secure physical timer, exclusively owned by the application
// watchdog. Separate from the BCM system counter used by timer.c.
bool execution_timer_init(void);
uint64_t execution_timer_frequency(void);
uint64_t execution_timer_now(void);
uint64_t execution_timer_control(void);
bool execution_timer_irqs_enabled(void);
void execution_timer_stop(void); // Deassert source, disable/clear PPI pending.
void execution_timer_start(uint64_t deadline); // Caller has masked IRQs.
