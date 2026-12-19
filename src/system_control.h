#pragma once
#include <stdint.h>

typedef struct { uint64_t outcome, action, serial, reason; } system_irq_outcome_t;
system_irq_outcome_t system_irq_request(unsigned int id, uint32_t action);
system_irq_outcome_t system_irq_request_status(unsigned int id);
// Foreground only, after claim release. One IRQ-specific pending request.
void system_control_step(void);
