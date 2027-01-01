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
  EL0_CONTEXT_QUARANTINED, // Uncertain resources; never reusable.
  EL0_CONTEXT_INTERRUPTED, // Saved IRQ state; policy runs after trusted return.
  EL0_CONTEXT_STAGED, // Live APPLICATION owner, not yet permitted to execute.
  EL0_CONTEXT_BLOCKED // Live APPLICATION with a claim-free process-owned wait.
} el0_context_state_t;

typedef enum { EL0_WAIT_NONE, EL0_WAIT_DEADLINE, EL0_WAIT_EVENTS } el0_wait_kind_t;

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
  execution_account_t execution; // Exact-instance policy and counter ticks.
  el0_wait_kind_t wait_kind;
  uint64_t wait_deadline; // Uptime, meaningful when wait_events selects deadline.
  uint64_t wait_events, wait_blocks; // Active selections; saturating actual blocks.
  uint64_t result;
  uint64_t kernel_failures;
  uint64_t expected_daif;
  vaddr_t virtual_stack;
  paddr_t physical_stack;
  paddr_t physical_data;
  el0_stack_probe_t stack_mapping;
  bool space_corrupt; // Ownership/release failure; retained record cannot reuse.
  uint64_t address_space_root;
  uint64_t entered_root;  // Actual TTBR0 read at the assembly entry callback.
  uint64_t trapped_root; // Actual TTBR0 on the owned synchronous exception.
  uint64_t restored_root; // Actual TTBR0 read before the trusted EL1 return.
} el0_context_info_t;

// Pure observation adapters. Neither flag has independently mutable state.
static inline bool el0_context_info_allocated(const el0_context_info_t *info) {
  return info->state!=EL0_CONTEXT_EMPTY;
}
static inline bool el0_context_info_switch_valid(const el0_context_info_t *info) {
  return info->entered_root && info->restored_root &&
      info->entered_root==info->address_space_root &&
      info->trapped_root==info->address_space_root &&
      info->entered_root!=info->restored_root;
}

typedef struct {
  exception_frame_t frame; // Includes raw ESR/FAR, fault PC and every GPR.
  bool far_valid;
  execution_evidence_t evidence;
} el0_context_fault_t;

typedef struct {
  exception_frame_t interrupted; // Original IRQ or late synchronous trap.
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
// user_tp is the opaque register captured by the lower-EL vector before C.
bool el0_context_handle_interrupt(exception_frame_t *frame,
    exception_frame_t *expected_continuation, uint64_t user_tp);

typedef enum {
  PROCESS_OK = USER_SPACE_OK, PROCESS_REJECTED = USER_SPACE_REJECTED,
  PROCESS_UNAVAILABLE = USER_SPACE_UNAVAILABLE, PROCESS_FAILED = USER_SPACE_FAILED,
  PROCESS_CORRUPT = USER_SPACE_CORRUPT
} process_result_t;

// Trusted transactional creation targets EMPTY only. Factory initializes
// private data/stack once. No process, PID or output is published on failure.
// Diagnostic creation preserves its distinct zero-data/frame contract and
// is absent from production and publishes READY under its trusted contract.
// APPLICATION (including development fixtures) publishes STAGED.
process_result_t el0_context_create_diagnostic(unsigned int slot,
    const application_t *application,
    const exception_frame_t *initial, process_ref_t *created);
process_result_t el0_context_create_application(unsigned int slot,
    const application_t *application,
    process_ref_t *created);
// Exact STAGED APPLICATION -> READY, without entry, allocation, grants,
// memory initialization or frame replacement. Requires idle validated mappings,
// no transition/claim/borrow, and the ordinary execution prerequisites.
process_result_t el0_context_launch(process_ref_t reference);
// Trusted preparation only: live STAGED APPLICATION, no entry/claim/borrow.
bool el0_context_set_execution_policy(process_ref_t reference, execution_policy_t policy);
bool el0_context_resume(process_ref_t reference);
typedef enum {
  EL0_DISPATCH_SKIP, EL0_DISPATCH_READY, EL0_DISPATCH_INVALID
} el0_dispatch_candidate_t;
// Read-only foreground selection, no topology audit. READY/INVALID supply an
// exact live launched APPLICATION reference; INVALID must be retired safely.
el0_dispatch_candidate_t el0_context_dispatch_candidate(unsigned int slot,
    process_ref_t *process);
// Adds unpublished creation and scoped-borrow exclusions to the ordinary
// foreground transition/claim exclusion, without auditing mappings.
bool el0_context_dispatch_quiescent(void);
// Exact terminated/reclaimed owner only, idle and outside every transition
// and claim. Attachment and evidence remain until factory destruction succeeds.
// CORRUPT quarantines the retained record; there is no live reset interface.
process_result_t el0_context_destroy(process_ref_t reference);
// Read-only authoritative space views, scoped to a bounded trusted operation.
// Empty slots return NULL; observations never authorize root selection.
const user_space_t *el0_context_space(process_ref_t reference);
const user_space_t *el0_context_slot_space(unsigned int slot);
// Healthy live ownership, independent of copy/execution eligibility. Checks
// the exact factory association and owned mapping topology; no root selection.
bool el0_context_owned_live(process_ref_t reference);
// Trusted administrative preparation: idle/quiescent, valid owned APPLICATION
// in STAGED/READY/YIELDED. Does not authorize user-memory copies or execution.
bool el0_context_preparation_ready(process_ref_t reference);
// Private root-selection boundary: exact READY/YIELDED owner only, never STAGED.
const user_space_t *el0_context_execution_space(process_ref_t reference,
    user_space_ref_t *owner);
// Exact current instance, live lifetime (including STAGED), no ownership failures.
// This is liveness, not a domain grant or a service-claim check.
bool el0_context_instance_live(unsigned int id, uint64_t instance);
// Trusted process termination after restoring idle execution, with no
// active transition/claim. Does not itself interrupt or schedule EL0.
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
// Foreground copy admission: READY/YIELDED/SYSCALL only, never STAGED; idle TTBR0,
// and the slot's original immutable address space and private backing.
bool el0_context_user_memory_ready(unsigned int id);
// Same admission boundary; borrowed authoritative description for a bounded
// foreground copy. Does not expose mutable process or saved-frame storage.
const user_space_t *el0_context_memory_space(unsigned int id);
// Global structural observation: no active/borrowed execution transition,
// serial diagnostic or service claim on any process. Does not itself
// validate mappings/backing; combine with user_memory_ready for admission.
bool el0_context_foreground_quiescent(void);

// Kernel-only copied request view, sourced from the persistent user frame.
// No frame pointer or user-visible kernel structure escapes.
typedef struct {
  uint64_t operation;
  uint64_t arguments[6];
} el0_syscall_request_t;

// Current exact APPLICATION claimant. Optional output is cleared on denial.
// The claim pins ownership; no observation snapshot or slot recapture escapes.
bool el0_context_application_claim(unsigned int id,process_ref_t *process);

// Immediate slot-only claim primitives, called after exact coordinator
// validation; never retain a slot-only request across foreground boundaries.
// One synchronous foreground service claim at a time. Begin requires an
// outstanding request and admitted user-memory environment. While claimed,
// creation/destruction/resume and another begin reject, including the peer.
bool el0_context_syscall_begin(unsigned int id, el0_syscall_request_t *call);
bool el0_context_syscall_owned(unsigned int id);
// Only the claimed context can complete, exactly once. Changes only x0/x1
// and SYSCALL -> YIELDED, without incrementing yields or changing result.
// Nonzero status forces result zero. ELR/SP/SPSR remain untouched.
bool el0_context_syscall_complete(unsigned int id, int64_t status,
    uint64_t result);
// APPLICATION only, same owned claim: SYSCALL -> EXITED, release once.
// Retains the complete frame, diagnostic result and identity until destruction.
bool el0_context_syscall_exit(unsigned int id, int32_t status);
// Under the exact existing claim: complete an expired/invalid request or
// install a scalar deadline wait and release the claim coherently.
bool el0_context_syscall_sleep(process_ref_t reference, uint64_t deadline_us);
bool el0_context_syscall_wait(process_ref_t reference,uint64_t events,
    uint64_t midi_resource,uint64_t deadline_us);
// Foreground only; all actionable deadline/event waits, no EL0 entry or claim.
// False indicates an invariant failure. Busy execution/claims defer the pass.
bool el0_context_deadlines_step(void);
// Fresh-clock idle hint, bounded by cap_us. Zero for observed actionable waits.
uint64_t el0_context_idle_delay_us(uint64_t cap_us);
// user_tp is opaque lower-vector state, never a trusted pointer.
bool el0_context_handle_exception(exception_frame_t *frame, uint64_t user_tp);

// Exception/armed-IRQ only; copies the active authoritative owner by value.
bool el0_context_capture_execution(const exception_frame_t *frame,
    execution_evidence_t *evidence);

// Retained attachment blocks independent factory destruction. The private
// process release path authorizes destruction without detaching early.
bool el0_context_space_attached(const user_space_t *space);

// Fixed persistent process metadata, a subset of linked kernel storage.
uint64_t el0_context_storage_bytes(void);
