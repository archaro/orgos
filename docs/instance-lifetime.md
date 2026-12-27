# Instance lifetime, authority and reclamation

The context owner separates execution state from instance liveness and
resource reclamation. These are trusted, core-0 mechanisms shared by all
application coordinators. Console execution consumes them; it does not own
termination, cleanup or reuse eligibility. The two fixed-capacity process
records retain nonzero boot-unique 64-bit identities and own
allocator-backed spaces. Counter exhaustion rejects admission without
mutation, including after destruction.

## Exact process references

Kernel-private `process_ref_t` contains a table `slot` and its boot-unique
`instance`. The instance is authoritative identity; the slot only selects
storage. Slot zero is valid. Instance zero denotes no association and is
never a wildcard for an occupied slot. A reference confers no authority.

The context owner returns references from successful admission or through
`el0_context_reference(slot, &reference)` for immediate inspection. Retain
that value for later work: recapturing the current occupant would discard
the expected identity. Checked slot lookup remains constant time.

These checks have separate meanings:

- `el0_context_associated(reference)` matches the retained instance,
  including a terminated process awaiting cleanup or inspection.
- `el0_context_live(reference)` additionally requires current liveness and
  healthy execution state. It does not grant resources or permit entry.
- Resume checks execution state, original mappings, backing, watchdog and
  foreground ownership before entry. Syscall service establishes its own
  exclusive claim after exact-reference validation.
- Destruction and subsequent creation separately require authoritative
  reclamation and EMPTY eligibility. Exact identity or application death is insufficient.

Resume, syscall service, termination, destruction, administrative grants
and terminal assignment accept exact references. Invalid references reject
before revocation, stale-owner reconciliation or other persistent effects.
Fault and timeout getters also require the expected association.
The process retains one termination-evidence record and the original saved
frame. Fault and watchdog details share storage, selected by termination
kind. Getters construct independent snapshots; the supervisor retains its
own snapshot before destroying a completed process.
Allocation presence and switch validity are derived from copied lifecycle
and root observations. They are not independently mutable process fields.
An allocation-presence observation does not replace factory page accounting.
Destruction rejects both empty slots and live processes.

Slot-only info/frame enumeration, empty-slot selection and scoped space
observations remain legitimate. The immediate begin/complete/copy and
endpoint paths use slots under the exact coordinator or synchronous claim;
they are not delayed management requests. Existing domain, MIDI, USB and
terminal records already retain slot/instance pairs and keep their native
ownership rules without an additional stored identity.

The console supervisor stores its admitted reference. Fixed development
coordinators retain references returned by their own admissions and clear
them only after successful destruction. They never adopt an unexpected
occupant. Deferred IRQ-control work also retains an exact reference and
revalidates live domain authority before execution. Historical
architectural evidence is [captured by value](execution-evidence.md) under
the original execution owner; a recorded root PA never supplies process
authority.

## States and termination

Copied `el0_context_info_t` observations include:

| Field | Meaning |
| --- | --- |
| state | Execution/suspension state; INTERRUPTED awaits timeout policy |
| lifetime | NONE for EMPTY, LIVE after admission, TERMINATED after death |
| termination | NONE, EXIT, FAULT, TRUSTED or EXECUTION_TIMEOUT |
| reclamation | NONE while live; COMPLETE, PENDING or BLOCKED after death |

Liveness permits eligibility checks; it is not itself any domain grant.
`el0_context_instance_live(id, instance)` requires the exact nonzero
association, live execution state and no kernel execution failures. A
terminated instance cannot resume, use controlled copies or acquire new
authority, even when no foreground reconciliation has run.

Normal APPLICATION EXIT and approved diagnostic exit mark termination
inside their authoritative completion paths. Owned synchronous faults do
the same while retaining the raw frame, ESR/FAR and fault PC. No privileged
cleanup or UART discard runs in exception context. Unexpected execution
probe failures also terminate any otherwise live instance after restoration.

`el0_context_terminate(reference)` is a trusted APPLICATION cancellation
entry point. It requires the exact identity, foreground quiescence and idle
root for a live instance. It records EXITED/TRUSTED and retains the saved
frame; it does not claim normal completion or a fault. Repeating it for the
same terminated instance succeeds without changing evidence. Stale or peer
associations reject. The [execution watchdog](execution-watchdog.md) uses the
same lifetime termination operation after its owned IRQ interruption has
restored the trusted continuation. Its timeout reason remains distinct.

Every termination immediately revokes matching USB policy authority and
terminal operation permission. Reclamation remains separate. Exit status,
fault frame, identity, image/backing associations and private bytes remain
available while cleanup is outstanding. Application death is never proof
that hardware or DMA has stopped.

## Destruction and creation barriers

`el0_context_destroy()` accepts an exact terminated process only after both
stored and authoritative resource status are COMPLETE. It requires idle
TTBR0, no active continuation, execution or service claim and finalized
captured fault/timeout evidence. The attachment remains authoritative
during factory unregistration, translation invalidation and ledger release.
Only successful destruction publishes EMPTY. Recoverable rejection
preserves metadata, evidence and backing; ownership/release corruption
prevents reuse and retains uncertain resources. See [process
creation](application-admission.md).

Creation targets EMPTY only. It never overwrites EXITED or FAULTED, even
when resources are reclaimed. Replacement explicitly destroys the old
process and then independently creates a fresh one. Failed fresh creation
can therefore leave an empty slot; it cannot restore the destroyed process.
Neither operation transfers old grants. Development teardown explicitly
terminates, reclaims and destroys; there is no live-reset bypass.

## Foreground cleanup and subsystem integration

The main loop calls `el0_context_reclaim_step()` after USB/MIDI service and
before selecting a terminal consumer. The console coordinator also calls
it after execution/service. Calls during execution, serial diagnostics or
any service claim do nothing. Each admitted call performs one bounded
terminal step and USB stale-authority reconciliation, then refreshes the
two terminated slots' reclamation observations. It never destroys slots or
discards their retained evidence.

`instance_resources.c` contains explicit subsystem calls, without callback
registration or generalized resource objects. Its status query is
observational; only COMPLETE permits reuse. PENDING means more foreground
work may progress. BLOCKED is reserved for a participating owner's retained
unsafe/uncertain condition needing external progress or operator action;
MIDI native-release or session failures can report BLOCKED. Do not convert
it to COMPLETE merely because retries or a timeout have expired.

Future resource owners must retain native records against `(id, instance)`:

- Deny new operations once the context is no longer live.
- Revoke operation permission at the nonblocking termination boundary.
- Perform a bounded, repeatable cleanup step in the foreground.
- Report PENDING/BLOCKED while any original-generation ownership remains.
- Report COMPLETE only after safe release; retain enough evidence meanwhile.

Add explicit revoke/status/step participation in this module. A subsystem
with uncertain hardware ownership must retain its native records and keep
reuse blocked. MIDI resource and SysEx cleanup participate through their
original-generation native ownership records.

## Domain authority and terminal ordering

`instance_authority` validates exact `process_ref_t` grant associations.
Binding validates the supplied exact reference with the context owner and
requires an empty record, a healthy READY/YIELDED APPLICATION and the
existing mapping and
foreground admission checks. Observational matching requires exact current
liveness. Matching revocation is idempotent and cannot revoke a replacement.
Shared grant/reconciliation helpers validate a candidate before clearing stale
ownership and reconcile only at quiescent foreground boundaries. USB hardware
authority retains request cancellation before clearing its old association;
system grants retain reconciliation of their three independent records.
Each domain owns its separate record and applies its operation/claim rules;
there is no universal privilege or application-image authorization.

USB SET retains its existing endpoint, ABI and single independent grant.
Its handler additionally requires an owned APPLICATION syscall claim.
Revocation removes permission without undoing persistent enumeration policy.
Read-only USB observations need no grant. Terminal ownership cannot confer
USB authority.

The independent memory-observation grant uses the same trusted association
and explicit termination/destruction/creation hooks. It permits endpoint 5's
address-bearing records, with no allocation or physical-access authority.
It has no deferred resource cleanup. Public aggregates require no grant;
see [memory information](memory-information.md).

The terminal retains its own context/instance and bounded receive epoch.
Termination changes APPLICATION or GRANT_PENDING to RECLAIM_PENDING
immediately, without UART work. The association remains an outstanding
resource until the normal discard step observes the required boundary and
publishes KERNEL. Neither ordinary consumer may read during handover.
Continuous receive traffic can postpone completion indefinitely, keeping
process destruction and replacement unavailable. No timeout or
automatic console recovery policy bypasses this boundary.

Console reporting waits for both terminal return and completed instance
reclamation. It leaves completion/fault evidence for explicit inspection.
See [terminal ownership](terminal.md) and [verification](testing.md).

System IRQ-observation and mapping-audit control grants participate in the
same exact-instance revocation mechanism. Unstarted IRQ requests revalidate
live authority after claim release and cancel on revocation/replacement.
Already armed observations and global audit measurements keep their existing
lifetime; revocation neither clears retained evidence nor stops profiling.
See [system authority and control](system-information.md).

## Administrative policy grants

USB automatic enumeration, MIDI automatic attachment and MSI servicing use
independent live-instance grants. The application resource owner revokes
them alongside observation/IRQ/audit and terminal permissions. Revocation
has no asynchronous policy resource to reclaim and does not restore
subsystem configuration. Established policy persists independently of
exit, fault, watchdog termination, destruction and fresh creation. See
[subsystem policy](subsystem-policy.md) for independent boot grants and control
contracts. Terminal handover remains a separate reclamation barrier.

## USB request responsibility

The independent USB hardware grant participates in immediate resource-owner
revocation. Matching QUEUED requests become CANCELLED with retained evidence;
RUNNING work remains USB-owned through completion, retirement or quarantine.
Records copy identities and arguments by value and pin no application
memory, so history and started work do not retain the application context.
Existing terminal and other resource barriers continue to apply. Reuse
never transfers old request-owner permission. See
[request retention and lifetime](usb-hardware-requests.md).

## Logical MIDI permissions

The trusted MIDI resource table participates in revoke/status/step
alongside terminal handover. Revocation marks exact owned rows pending
without native work. At most one native session cancellation and one
permission release are attempted per foreground step; failures retain
pending or blocked rows, owner tuple and original handle. Exact destruction
consults the production table after termination. Live destruction and
PENDING/BLOCKED reclamation reject while preserving backing and evidence.
Creation accepts EMPTY only. Safely released output permissions do not pin
a context merely because independent USB/output work continues.
Provisioning authority is revoked independently. The [MIDI resource
contract](midi-resources.md) defines original-generation retirement and
native claim guards. The [MIDI I/O contract](midi-io.md) defines
cancellation ordering, retained blocked reasons and the boundary between
application permissions and continuing subsystem-owned output.


## Automatic console consumer

The [console supervisor](console-supervisor.md) consumes these mechanisms.
It preserves signed completion and architectural evidence before destruction,
waits for native and terminal reclamation, destroys the old process and
uses ordinary factory-backed creation for
a fresh identity and independent grants. Its recovery deadlines stop
automation without modifying cleanup results or allowing unsafe reuse.
Subsystem policies and accepted output survive; application opens and
SysEx sessions are never automatically reconstructed.
