#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "exceptions.h"
#include "el0_stack.h"
#include "instance_resources.h"
#include "execution_watchdog.h"
#include "process_ref.h"
#include "process_limits.h"
#include "execution_evidence.h"

// Enumeration/construction only: captures the current nonzero association.
// Retain the result across calls; never recapture to authorize a delayed act.
bool el0_context_reference(unsigned int slot, process_ref_t *reference);
bool el0_context_associated(process_ref_t reference);
bool el0_context_live(process_ref_t reference);
bool el0_context_empty(unsigned int slot);

typedef enum {
  EL0_INSTANCE_NONE,
  EL0_INSTANCE_LIVE,
  EL0_INSTANCE_TERMINATED
} el0_instance_state_t;

typedef enum {
  EL0_TERMINATION_NONE,
  EL0_TERMINATION_EXIT,
  EL0_TERMINATION_FAULT,
  EL0_TERMINATION_TRUSTED,
  EL0_TERMINATION_EXECUTION_TIMEOUT
} el0_termination_t;

typedef enum {
  EL0_CONTEXT_EMPTY,
  EL0_CONTEXT_READY,
  EL0_CONTEXT_RUNNING,
  EL0_CONTEXT_YIELDED,
  EL0_CONTEXT_EXITED,
  EL0_CONTEXT_FAULTED,
  EL0_CONTEXT_SYSCALL, // Quiescent, outstanding request; cannot resume.
  EL0_CONTEXT_INTERRUPTED // Saved IRQ state; policy runs after trusted return.
} el0_context_state_t;

typedef enum {
  EL0_WORKLOAD_NONE,
  EL0_WORKLOAD_DIAGNOSTIC,
  EL0_WORKLOAD_APPLICATION
} el0_workload_t;

typedef enum {
  EL0_COMPLETION_NONE,
  EL0_COMPLETION_DIAGNOSTIC,
  EL0_COMPLETION_APPLICATION_EXIT
} el0_completion_reason_t;

typedef struct {
  el0_context_state_t state;
  el0_workload_t workload; // Trusted admission identity, independent of PC.
  el0_completion_reason_t completion_reason;
  int32_t exit_status; // Meaningful only for APPLICATION_EXIT.
  uint64_t instance; // Nonzero start identity; zero for EMPTY.
  el0_instance_state_t lifetime;
  instance_reclaim_state_t reclamation;
  el0_termination_t termination;
  uint64_t resumptions;
  uint64_t yields;
  uint64_t result;
  uint64_t kernel_failures;
  uint64_t expected_daif;
  vaddr_t virtual_stack;
  paddr_t physical_stack;
  paddr_t physical_data;
  el0_stack_probe_t stack_mapping;
  bool address_space_ok;
  uint64_t address_space_root;
  uint64_t entered_root;  // Actual TTBR0 read at the assembly entry callback.
  uint64_t trapped_root; // Actual TTBR0 on the owned synchronous exception.
  uint64_t restored_root; // Actual TTBR0 read before the trusted EL1 return.
} el0_context_info_t;

typedef struct {
  exception_frame_t frame; // Includes raw ESR/FAR, fault PC and every GPR.
  bool far_valid;
  execution_evidence_t evidence;
} el0_context_fault_t;

typedef struct {
  exception_frame_t interrupted; // IRQ ESR/FAR are NOT fault syndromes.
  execution_watchdog_event_t execution;
  execution_evidence_t evidence;
  uint64_t continued_at; // Counter read after the assembly continuation.
} el0_context_timeout_t;

bool el0_context_get_timeout(process_ref_t reference,
    el0_context_timeout_t *timeout);
// IRQ core calls only after timer dispatch/quiescence/EOI (with strict
// unchanged-frame/MMU validation when the observer is armed). Consumes an
// exact owned expiry once. Saves
// original IRQ state and constructs the separately trusted EL1 continuation.
bool el0_context_handle_interrupt(exception_frame_t *frame,
    exception_frame_t *expected_continuation);

// Admission targets: zero instance requires EMPTY; nonzero requires the
// exact retained association. Optional created output changes only on success.
// Two static slots, foreground only. The trusted caller supplies initial
// GPRs, a linked user-code PC, aligned private-stack SP and EL0t/NZCV.
// DAIF is inherited from the trusted EL1 continuation on first entry.
// Start accepts EMPTY/fully reclaimed EXITED, clears private backing;
// it copies the frame but does not restore application template data.
// No allocation or loading occurs.
// Each successful start has a unique nonzero instance, never reused after
// reset. Exhaustion rejects start. Instance is observation, not authority.
bool el0_context_start(process_ref_t expected,
    const exception_frame_t *initial, process_ref_t *created);
// Sole trusted static image; zero GPRs/NZCV/LR, descriptor entry and stack
// top. Clears the full private extents, then restores only initialised data.
// All validation precedes mutation; no arbitrary image/frame arguments.
bool el0_context_start_application(process_ref_t expected,
    process_ref_t *created);
bool el0_context_resume(process_ref_t reference);
// Reset discards this slot, its raw fault and any unclaimed request only
// when resources permit reuse. Rejection never terminates or revokes it.
// Call completion retains stack ownership in YIELDED; reset releases it.
// No mutation during a transition or a claimed foreground request.
// A zero-instance target succeeds only as an EMPTY, quiescent no-op.
bool el0_context_reset(process_ref_t reference);
// Exact current instance, live execution and no kernel execution failures.
// This is liveness, not a domain grant or a service-claim check.
bool el0_context_instance_live(unsigned int id, uint64_t instance);
// Trusted APPLICATION termination after restoring idle execution, with no
// active transition/claim. Future watchdog policy can use this boundary
// after interruption; this API does not itself interrupt or schedule EL0.
// Preserves saved frame, records TRUSTED termination, revokes permissions.
// Repeat for the same terminated instance is harmless; stale/peer IDs deny.
bool el0_context_terminate(process_ref_t reference);
// Bounded foreground reconciliation, independent of console/session policy.
// Retains all instance/evidence/backing while PENDING or BLOCKED.
void el0_context_reclaim_step(void);
bool el0_context_get_info(unsigned int id, el0_context_info_t *info);
// Slot-only read-only enumeration; retain/check an exact reference for
// observations that must belong to a particular process. No private mutable
// context or transient frame escapes.
bool el0_context_get_frame(unsigned int id, exception_frame_t *frame);
// Returns false (and clears the output) unless a fault record is retained.
bool el0_context_get_fault(process_ref_t reference,
    el0_context_fault_t *fault);
bool el0_context_owns_stack(unsigned int id);
// Foreground admission: quiescent READY/YIELDED/SYSCALL, idle TTBR0,
// and the slot's original immutable address space and private backing.
bool el0_context_user_memory_ready(unsigned int id);
// Same admission boundary; borrowed authoritative description for a bounded
// foreground copy. Does not expose mutable process or saved-frame storage.
const user_space_t *el0_context_memory_space(unsigned int id);
// Global structural observation: no active/borrowed execution transition,
// serial diagnostic or service claim on either slot. Does not itself
// validate mappings/backing; combine with user_memory_ready for admission.
bool el0_context_foreground_quiescent(void);

// Kernel-only copied request view, sourced from the persistent user frame.
// No frame pointer or user-visible kernel structure escapes.
typedef struct {
  uint64_t operation;
  uint64_t arguments[6];
} el0_syscall_request_t;

// Immediate slot-only claim primitives, called after exact coordinator
// validation; never retain a slot-only request across foreground boundaries.
// One synchronous foreground service claim at a time. Begin requires an
// outstanding request and admitted user-memory environment. While claimed,
// reset/start/resume and another begin are rejected, including on the peer.
bool el0_context_syscall_begin(unsigned int id, el0_syscall_request_t *call);
bool el0_context_syscall_owned(unsigned int id);
// Only the claimed context can complete, exactly once. Changes only x0/x1
// and SYSCALL -> YIELDED, without incrementing yields or changing result.
// Nonzero status forces result zero. ELR/SP/SPSR remain untouched.
bool el0_context_syscall_complete(unsigned int id, int64_t status,
    uint64_t result);
// APPLICATION only, same owned claim: SYSCALL -> EXITED, release once.
// Retains the complete frame, diagnostic result and identity until reset/start.
// Only fully reclaimed EXITED releases backing for the serial diagnostic.
bool el0_context_syscall_exit(unsigned int id, int32_t status);
bool el0_context_handle_exception(exception_frame_t *frame);

// Exception/armed-IRQ only; copies the active authoritative owner by value.
bool el0_context_capture_execution(const exception_frame_t *frame,
    execution_evidence_t *evidence);

// Any retained context attachment blocks factory destruction. Future detach
// belongs after original evidence finalization and resource reclamation.
bool el0_context_space_attached(const user_space_t *space);
