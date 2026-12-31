#pragma once
#define PREEMPT_SEED 0
#define PREEMPT_STARTED 8
#define PREEMPT_PROGRESS 16
#define PREEMPT_CHECKSUM 24
#define PREEMPT_CONTROL_BYTES 32
#ifndef __ASSEMBLER__
#include "el0_context.h"
process_result_t el0_context_create_preemption_fixture(unsigned int slot,
    const application_t *application, process_ref_t *created);
void development_preemption_prepare(void);
void development_preemption_step(void);
#endif
