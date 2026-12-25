# Instance lifetime, authority and reclamation

The context owner separates execution state from instance liveness and
resource reclamation. These are trusted, core-0 mechanisms shared by all
application coordinators. Console execution consumes them; it does not own
termination, cleanup or reuse eligibility. The two static contexts and
nonzero boot-unique 64-bit identities are unchanged. Counter exhaustion
rejects admission without mutation, including after reset.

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

`el0_context_terminate(id, instance)` is a trusted APPLICATION cancellation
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

## Reuse barriers

Both `el0_context_reset()` and the common diagnostic/application admission
path consult the resource barrier before mutation. A terminated instance
must have COMPLETE reclamation, with no outstanding subsystem association.
Live reset also requires no outstanding resources. A live terminal owner
therefore cannot be silently reset: trusted cancellation initiates its
termination and bounded reclamation first. Rejected reset or admission
does not implicitly terminate, revoke, scrub, consume an identity, discard
evidence or change a peer.

Successful reset revokes remaining synchronous authority and clears the
slot without an immediate scrub promise. Direct admission from fully
reclaimed EXITED revokes old authority, scrubs backing and publishes a
fresh identity only after all fallible validation. FAULTED still requires
explicit reset. No replacement inherits grants. The serial `el0` test also
treats unreclaimed EXITED backing as owned, preventing a scrub bypass.

## Foreground cleanup and subsystem integration

The main loop calls `el0_context_reclaim_step()` after USB/MIDI service and
before selecting a terminal consumer. The console coordinator also calls
it after execution/service. Calls during execution, serial diagnostics or
any service claim do nothing. Each admitted call performs one bounded
terminal step and USB stale-authority reconciliation, then refreshes the
two terminated slots' reclamation observations. It never resets slots or
discards their retained evidence.

`instance_resources.c` contains explicit subsystem calls, without callback
registration or generalized resource objects. Its status query is
observational; only COMPLETE permits reuse. PENDING means more foreground
work may progress. BLOCKED is reserved for a participating owner's retained
unsafe/uncertain condition needing external progress or operator action;
no currently implemented owner reports BLOCKED. Do not convert it to
COMPLETE merely because retries or a timeout have expired.

Future resource owners must retain native records against `(id, instance)`:

- Deny new operations once the context is no longer live.
- Revoke operation permission at the nonblocking termination boundary.
- Perform a bounded, repeatable cleanup step in the foreground.
- Report PENDING/BLOCKED while any original-generation ownership remains.
- Report COMPLETE only after safe release; retain enough evidence meanwhile.

Add explicit revoke/status/step participation in this module. A subsystem
with uncertain hardware ownership must retain its native records and keep
reuse blocked. MIDI resource records and SysEx cleanup are not implemented.

## Domain authority and terminal ordering

`instance_authority_t` supplies a narrowly shared trusted association.
Binding reads context identity from the context owner and requires an empty
record, a healthy READY/YIELDED APPLICATION and the existing mapping and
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
and explicit termination/reset/replacement hooks. It permits endpoint 5's
address-bearing records, with no allocation or physical-access authority.
It has no deferred resource cleanup. Public aggregates require no grant;
see [memory information](memory-information.md).

The terminal retains its own context/instance and bounded receive epoch.
Termination changes APPLICATION or GRANT_PENDING to RECLAIM_PENDING
immediately, without UART work. The association remains an outstanding
resource until the normal discard step observes the required boundary and
publishes KERNEL. Neither ordinary consumer may read during handover.
Continuous receive traffic can postpone completion indefinitely, keeping
reset, replacement and serial backing reuse unavailable. No timeout or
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
exit, fault, watchdog termination, reset and replacement. See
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

The trusted MIDI resource table participates in revoke/status/step alongside
terminal handover. Revocation marks exact owned rows pending without native
work. At most one native session cancellation and one permission release are
attempted per foreground step;
failures retain pending or blocked rows, owner tuple and original handle.
Both reset and direct replacement admission consult the production table,
including resources owned by a still-live instance. Rejected reuse preserves
permission, backing and evidence. Safely released output permissions do not
pin a context merely because independent USB/output work continues.
Provisioning authority is revoked independently. The
[MIDI resource contract](midi-resources.md) defines original-generation
retirement and native claim guards. The [MIDI I/O contract](midi-io.md)
defines cancellation ordering, retained blocked reasons and the boundary
between application permissions and continuing subsystem-owned output.


## Automatic console consumer

The [console supervisor](console-supervisor.md) consumes these mechanisms.
It preserves signed completion and architectural evidence before reset,
waits for native and terminal reclamation, then uses ordinary admission for
a fresh identity and independent grants. Its recovery deadlines stop
automation without modifying cleanup results or allowing unsafe reuse.
Subsystem policies and accepted output survive; application opens and
SysEx sessions are never automatically reconstructed.
