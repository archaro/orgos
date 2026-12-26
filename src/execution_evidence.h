#pragma once
#include "mmu.h"
#include "exceptions.h"
#include "process_ref.h"

// Attribution is supplied by the live execution owner, never a root lookup.
typedef enum {
  EXECUTION_OWNER_NONE, EXECUTION_OWNER_KERNEL, EXECUTION_OWNER_PROCESS,
  EXECUTION_OWNER_SERIAL
} execution_owner_t;
typedef struct {
  bool expected, inspected, valid;
  paddr_t expected_pa;
  mmu_descriptor_info_t actual;
} instruction_evidence_t;
typedef struct {
  execution_owner_t owner;
  process_ref_t process; // Meaningful only for OWNER_PROCESS.
  unsigned int workload;
  application_identity_t image;
  uint64_t entry;
  bool image_available;
  bool captured, stack_valid, continuation_valid, finalized;
  mmu_info_t machine, returned_machine;
  paddr_t root, stack_pa, stack_end, data_pa, data_end;
  application_range_t stack, writable, text;
  user_diagnostic_mapping_t diagnostic;
  instruction_evidence_t instruction;
  bool stack_inspected, stack_mapping_valid;
  mmu_descriptor_info_t stack_descriptor;
  exception_frame_t continuation;
} execution_evidence_t;

// Capture under an authoritative ownership association. Invalid user PC/SP
// are observations, not kernel failures. No borrowed objects escape.
void execution_evidence_capture(execution_evidence_t *e,
    const user_space_t *space, const exception_frame_t *frame);
void execution_evidence_finalize(execution_evidence_t *e,
    const exception_frame_t *continuation);
