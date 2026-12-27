# Normal application termination

APPLICATION instances terminate through `SYSCALL_EXIT` (3), using the
existing `svc #0` ABI and foreground service claim.
[Ordinary startup](application-startup.md) passes main() returns through the
same `orgos_exit(int)` wrapper as explicit application completion. There is
no scheduler or general loader.

An over-budget execution entry can also terminate through the separate
[execution watchdog](execution-watchdog.md), retaining IRQ timeout evidence
and an EXECUTION_TIMEOUT reason rather than a signed EXIT status or a
synchronous fault. Its reclamation and reuse barriers are the same.

## Argument and rejection contract

The full-width x8 selects EXIT. x0 must be the canonical 64-bit sign
extension of a signed 32-bit status; x1 through x5 must be zero.

| Signed status | x0 encoding |
| --- | --- |
| 0 | `0x0000000000000000` |
| 1 | `0x0000000000000001` |
| INT32_MAX | `0x000000007fffffff` |
| -1 | `0xffffffffffffffff` |
| INT32_MIN | `0xffffffff80000000` |

After establishing the trusted claim, the dispatcher first checks workload
identity: a non-APPLICATION caller receives EACCES, even with invalid
arguments. It then checks encoding and unused arguments: invalid input
receives EINVAL. In particular, `0x00000000ffffffff`,
`0x0000000080000000` and `0xffffffff7fffffff` are invalid.
Validation uses full-width intervals. Negative decoding subtracts the
negative interval base before a representable conversion; it does not
rely on out-of-range unsigned-to-signed narrowing.

Rejected EXIT is an ordinary returning syscall: x0 holds the signed
error, x1 is zero, other frame fields are preserved, the claim is released
and the caller can resume. Rejection records no completion reason.
Any signed application status, including a negative status, can instead
be a successful termination. It is never interpreted as a syscall error.

## Lifecycle and ownership

`syscall.c` represents returning and terminating outcomes explicitly.
It has no mutable context pointer. After dispatch, exactly one operation
of the existing context owner completes the claim:

| Event | Transition | Frame handling |
| --- | --- | --- |
| Returning call/rejected EXIT | SYSCALL to YIELDED | Only x0/x1 change |
| Successful EXIT | SYSCALL to EXITED | Entire frame retained |
| Approved diagnostic exit | RUNNING to EXITED | Existing diagnostic frame |
| Owned synchronous fault | RUNNING to FAULTED | Raw fault retained |

`el0_context_syscall_exit(id, status)` requires the current claim, SYSCALL
state, original admitted environment and APPLICATION identity. It records
`EL0_COMPLETION_APPLICATION_EXIT` and `int32_t exit_status`, transitions
straight to EXITED and clears the claim exactly once. It preserves image,
backing association, instance, saved frame, diagnostic result and yields.
No peer state or memory changes. No automatic reset or resumption occurs.

Wrong IDs, absent/wrong/duplicate claims, ineligible workloads and other
lifecycle states reject this trusted interface with false and no mutation.
An unexpected completion failure after admitted dispatch is a fatal kernel
invariant violation. `syscall_service()` and `syscall_resume()` return true
for a handled EXIT regardless of its application status, and false for an
ineligible entry/service request. They do not re-enter after service.

The copied context snapshot exposes completion reason and signed status.
Only APPLICATION_EXIT makes exit_status meaningful. The existing result
field remains the diagnostic diagnostic value. Context status displays signed
application exit status only with the application completion reason;
diagnostic results and owned faults retain their distinct reporting.

## Retention and reuse

EXITED cannot resume or use controlled copies. Termination immediately
revokes administrative and terminal permission, but does not imply resource
release. Instance, completion reason/status,
saved frame, execution observations and factory attachment remain until
successful exact process destruction. Creation rejects any retained process,
even after COMPLETE reclamation. Live destruction and any release with
PENDING/BLOCKED resource ownership reject without revocation or detachment.

The separate serial EL0 diagnostic uses its own linked development backing;
it cannot overwrite retained process pages. The process owner destroys the
exact terminated/reclaimed instance before independently creating a fresh
one. New creation clears private backing and restores application data
through the factory, and publishes READY only after complete validation.
A later allocation/admission failure legitimately leaves that slot EMPTY.

The application-independent [lifetime mechanism](instance-lifetime.md) owns
revocation and bounded foreground cleanup; console reconciliation is not an
enforcement boundary. Diagnostic SVC admission is unchanged.

## Console inspection

EL0 `process list` discovers associations; `process status <slot>` pins the
exact reference throughout lifetime, memory and exception inspection.
`supervisor previous` observes retained signed completion and restricted
original fault/watchdog evidence after automatic safe replacement. Native
resume rejects EXITED/FAULTED contexts. Fixed development procedures and
host actual-path fixtures exercise normal EXIT and rejection semantics;
there is no privileged interactive resume/reset command.
