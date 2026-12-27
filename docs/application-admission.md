# Process creation and address-space ownership

`el0_context_create_application(slot, application, created)` constructs the
explicitly selected canonical catalogue application in an EMPTY process
slot. Configured capacity is normally four, with one execution context per
process. Unknown, missing or copied catalogue entries reject before
allocation. No caller-supplied entry, backing, mapping or public
process-control capability is accepted. Creation and destruction are
trusted foreground operations; there is no scheduler or runtime loader.

The process record owns an exact factory reference and its canonical
space description. The factory retains the matching process slot/instance
as a resource attachment, without duplicating process lifecycle state or
its allocation ledger. The nonzero process instance is the sole process
identity. Factory generations and diagnostic borrow tokens remain internal
resource identities. Observation pointers never authorize root selection.

## Transactional creation

Creation validates canonical application selection, EMPTY, workload policy,
identity availability, watchdog and IRQ readiness for APPLICATION,
foreground quiescence, idle TTBR0 and the full MMU environment. It then
constructs/registers a complete factory space, attaches it to the
prospective process identity, prepares the frame, checks its intended
executable leaf and audits complete mappings again. Only then is the record
published READY with its fresh boot-unique instance. IRQ masking prevents
observers from seeing a partially published record. No fallible preparation
remains after publication.

`PROCESS_OK` is zero. `PROCESS_REJECTED` means an ineligible request;
`PROCESS_UNAVAILABLE` means identity, allocator or factory capacity is
unavailable. `PROCESS_FAILED` denotes a recoverable construction/preparation
failure. `PROCESS_CORRUPT` denotes an ownership, mapping or release invariant
failure. Compare results explicitly. Optional output references change only
on success.

Recoverable failure destroys the unpublished candidate through the same
factory release path. The EMPTY target, process counter, peer private
resources, existing grants, policies, allocator counts and registered set
remain unchanged. A successfully constructed but rejected candidate can
consume a factory generation; it never consumes a process instance.
Uncertain rollback quarantines its record/resources and blocks reuse rather
than claiming an EMPTY slot or successful reclamation.

The factory initializes the stack once, clears the full writable capacity
and restores initialized application data at its logical offset. Application
admission does not repeat that work. The initial frame has the checked
image entry, aligned stack top in SP/SP_EL0 and zero GPRs, LR and NZCV.
DAIF is inherited from the separately trusted EL1 continuation at first entry.

Development-only `el0_context_create_diagnostic()` copies its trusted frame
before allocation, restricts PC to the linked diagnostic RX content and
validates stack/SPSR. It selects the factory's diagnostic initialization
contract: entirely zero writable data without copying the application
template. No second scrub or template copy is performed. Named APPLICATION
fault/watchdog/completion fixtures remain absent from production. Workload
identity cannot be acquired by branching to a particular PC.

## Selection, memory and evidence

`mmu_activate_process_space(reference)` resolves a live exact process and
its attached factory generation. The root selector resolves that
association once within the selection boundary before the existing
pre/post-switch full MMU audits. `mmu_activate_address_space()` cannot
select runtime roots by raw pointer. Diagnostic selection instead requires
a current transient factory borrow; process attachment refuses outstanding
borrows and prevents new diagnostic borrows or external return/destruction
of its backing.

Explicit foreground entry, the complete saved frame, trusted EL1 return,
owned synchronous/IRQ exceptions, watchdog policy, idle restoration and
copied-IPC claims retain their existing boundaries. Entry probes the actual
selected stack even when there is no peer. Where another process exists,
its real ownership and physical stack alias are checked; no linked static
space is treated as a fictitious peer process. Complete descriptor audits
continue to check private/table aliases, guards and permissions.

Controlled copies resolve the process's actual immutable image and backing,
including across private data pages. APPLICATION admits writable data,
stack and constant content under the existing access rules; DIAGNOSTIC
remains stack-only. An EMPTY slot has no process space. Current mapping
observations explicitly report allocated/quarantined backing. Historical
fault, timeout, IRQ and supervisor records remain copied values; destruction
or physical/root/metadata reuse does not reinterpret their attribution.

## Termination, reclamation and destruction

The lifecycle is EMPTY, creation, admitted execution, termination,
authoritative resource reclamation, destruction, EMPTY. Creation never
replaces a retained process. Replacement means successful destruction
followed by independent fresh creation; a later creation failure leaves
that slot empty and is not a transactional replacement failure.

Termination immediately revokes matching instance authority and preserves
frames, signed completion, evidence and space attachment. The existing
resource owner performs bounded foreground reconciliation, including the
terminal receive epoch and original-generation MIDI resources/sessions.
PENDING/BLOCKED never permits destruction or replacement.

`el0_context_destroy(reference)` requires the exact terminated process,
COMPLETE stored and authoritative resource status, no execution,
continuation, serial diagnostic or service claim, actual idle TTBR0 and
finalized captured fault/timeout evidence. It audits ownership and mapping
integrity before release. The process remains attached while the factory
withdraws registry eligibility, unconditionally invalidates old translations
and releases the independent allocation ledger in reverse order. EMPTY is
published only after complete successful factory destruction.

Recoverable refusal preserves the exact record, attachment, evidence and
pages. Ownership/release corruption marks the retained record unusable;
uncertain factory pages remain quarantined. Retained fault/timeout evidence
remains readable. There is no live-reset or detach/re-attach bypass.
Development coordinators explicitly terminate their own exact workloads,
run ordinary reclamation and destroy them.

## Console and remaining static provisioning

Automatic console startup uses normal process creation. The supervisor
assigns eight independent grants, requests terminal ownership and explicitly
executes the admitted instance. On completion it copies previous-instance
evidence, waits for authoritative reclamation, destroys the process and
applies restart pacing before fresh creation. Admission/allocation failure
causes retained degraded status; no static fallback exists. Partial grant
failure terminates/revokes the candidate and keeps cleanup barriers intact.

Production registers only idle plus occupied factory spaces. It contains no
static user table storage or static user mappings. Development retains the
two linked roots used by the separate serial EL0 test and its explicit
peer-alias probe. Their linked private reservations remain in both builds;
retiring those reservations and the separate legacy diagnostic is deferred.
They are never ordinary process backing or a console fallback.

See [the factory](user-space-factory.md), [instance
resources](instance-lifetime.md) and [physical process
acceptance](process-creation-testing.md).

Compiler frames and image reservations depend on the selected catalogue and
firmware environment. Record linked image end, protected-block count and
registered occupancy in timing comparisons. The [catalogue acceptance
schedule](application-catalogue-testing.md) records the current build
matrix. Compiler frames exclude callees and are not measured total stack
peaks. Physical latency requires the target procedure and foreground
profile.

Read-only [catalogue and process observations](process-observation.md)
distinguish embedded image membership, configured boot policy and actual
instances. The supervisor obtains an eligible empty slot and retains its
returned exact reference; ordinary admission grants no domain authority.
