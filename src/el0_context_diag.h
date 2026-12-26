#pragma once

// Fixed cooperative diagnostic payload, shared with its EL0 assembly.
#define EL0_CONTEXT_YIELD_SVC 0x40
#define EL0_CONTEXT_EXIT_SVC  0x41
#define EL0_CONTEXT_SLICES    6
#define EL0_CONTEXT_STACK_BYTES 304
#define EL0_CONTEXT_PROGRESS_OFFSET 272
#define EL0_CONTEXT_GUARD_OFFSET 280
#define EL0_CONTEXT_VARIANT_OFFSET 288
#define EL0_CONTEXT_PATTERN_OFFSET 296
#define EL0_CONTEXT_TARGET_OFFSET 264

#ifndef __ASSEMBLER__
#include "el0_context.h"

typedef enum {
  EL0_CONTEXT_DIAG_NORMAL,
  EL0_CONTEXT_DIAG_FAULT,
  EL0_CONTEXT_DIAG_CROSS,
  EL0_CONTEXT_DIAG_ALIAS
} el0_context_diag_variant_t;

typedef struct {
  el0_context_info_t execution; // Snapshot, never a second lifecycle.
  bool applicable; // Verdict belongs to this execution instance.
  // GPRs 0..30, SP 31, NZCV/mode 32, DAIF 33, PC 34, lifecycle 35.
  uint64_t context_failures;
  bool stack_ok;
  bool passed;
  bool fault_test;
  bool fault_test_passed;
  bool cross_stack_test;
  bool own_alias_test;
} el0_context_diag_info_t;

bool el0_context_diag_create(unsigned int id,
    const application_t *application,
    el0_context_diag_variant_t variant, process_ref_t *created);
bool el0_context_diag_resume(process_ref_t reference);
bool el0_context_diag_get_info(unsigned int id, el0_context_diag_info_t *info);
#endif
