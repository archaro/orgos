# Trusted terminal ownership

`src/terminal.h` is a kernel-private, core-0 foreground interface. It
coordinates access to the existing UART receive ring and authorizes the
[console IPC endpoint](ipc.md#raw-console-endpoint). Applications can use
the [public console API](application-runtime.md#bounded-raw-console-api);
the independently linked `APP=console` client uses that API.
The UART driver remains a mechanism without application authority policy.

## States and authority

| State | Input authority |
| --- | --- |
| KERNEL | No application receive consumer |
| GRANT_PENDING | Neither ordinary consumer; proposed instance recorded |
| APPLICATION | Only the recorded live APPLICATION instance |
| RECLAIM_PENDING | Neither ordinary consumer; former association retained |

Initial zero state is KERNEL, without a recovery guard.
`terminal_get_info()` returns a copied state/context/instance snapshot and
a transition serial, wrapping modulo 2^64. No mutable record escapes.

`terminal_request_grant(reference)` accepts a request, not a completed grant.
The context owner validates the exact slot/instance association before any
ownership mutation. Stale and zero-instance requests cannot adopt a new
occupant. External cancellation uses `terminal_instance_revoke(slot,
instance)`; the unconditional transition helper is private to the terminal.
It requires KERNEL, a trusted APPLICATION with a nonzero current instance,
READY or YIELDED state, no kernel execution failures, and its valid
existing user-memory environment. The context owner additionally supplies
`el0_context_foreground_quiescent()`: no active or borrowed transition,
serial EL0 diagnostic, or service claim on either context. This structural
observation alone does not validate mappings. In particular, target
user-memory readiness alone does not exclude a peer's service claim.
Rejected requests change no ownership or input state.

An accepted request records trusted identity and enters GRANT_PENDING.
It cannot replace an association; explicit reclamation must finish first.
There is no userspace grant/revoke operation or caller-supplied instance
credential. `terminal_revoke()` immediately enters RECLAIM_PENDING from
either GRANT_PENDING or APPLICATION; repeated revocation is harmless.

`terminal_syscall_authorized(caller)` independently checks APPLICATION
ownership, trusted caller ID, current nonzero instance, APPLICATION
workload, absence of kernel execution failures, SYSCALL state and a valid
owned service claim. It is observational: denial neither cleans up nor
discards input. A stale recorded association never authorizes a replacement
instance, even if reconciliation has not run. The console handler uses
this predicate; static endpoint sender admission remains separate.

## Foreground reconciliation and receive boundaries

`el0_context_reclaim_step()` calls `terminal_step()` after USB and bounded
MIDI service, before application progression. It does nothing during a
transition,
serial diagnostic or foreground service claim. The association survives
legitimate RUNNING execution and READY/YIELDED/SYSCALL suspension. At a
termination boundary, EXIT, FAULTED or trusted cancellation immediately
revokes matching permission and initiates reclamation, without UART work.
Foreground reconciliation also detects invalid environment or ownership.
Returning syscall errors retain a live owner's association.

Trusted execution coordinators must reconcile after entry and syscall
service, after reset/restart and before selecting a terminal consumer.
The main loop and automatic console supervisor supply that boundary.
Execution policy and presentation remain
outside the context owner. It explicitly invokes trusted
revocation and enforces the resource barrier. Existing synchronous
diagnostics retain their own execution/cleanup contracts; they do not
grant terminal access.

Each step makes at most one `uart_rx_discard_pending()` attempt. False
leaves handover pending. The outer loop services USB/MIDI and retains its
idle delay before another attempt, allowing IRQ receive progress.
Continuous traffic may postpone completion indefinitely. No hardware
receive data register is read by the terminal module.

After a successful grant discard observation, final identity/eligibility
validation must still succeed before APPLICATION is published. New bytes
after that observation belong to the new epoch and are not discarded
again. Final validation failure enters RECLAIM_PENDING and requires a
separate reclamation boundary; it never enables an unauthorized consumer.
An invalid proposed identity detected before the attempt also enters
reclamation without an immediate flush/retry.

Successful reclamation clears the association and publishes KERNEL. It
does not flush hardware TX or promise physical delivery: accepted output
can finish after ownership changes. Driver ring discards are separately
counted by `uart_rx_discards()`, not by the overrun counter.

The retained terminal association gates context reset and replacement,
including direct admission from EXITED. Neither may discard that identity
or scrub backing before reclamation completes. Rejected reset of a live
owner does not terminate it or revoke its authority. Trusted termination
first revokes operations; the receive boundary then completes resource
reclamation. See [instance lifetime](instance-lifetime.md).

## Application input and trusted output

Only authorized console IPC consumes received bytes in the foreground.
When KERNEL owns the terminal there is no interactive consumer, editor,
dispatcher or privileged prompt. Input cannot execute privileged commands.
IRQ reception and future bounded epoch discards remain active mechanisms.

The automatically admitted console in context 0 owns its editor, command
buffer, argument parsing and presentation entirely in EL0. It starts at
its prompt immediately, including after replacement. Exit/Ctrl-D and
restart abandon the suffix of their consumed READ batch. There is no
additional application delimiter guard. Input arriving after the kernel
handover boundary is new input; delayed old partial-line tails cannot be
authenticated. See [supervision](console-supervisor.md).

`console_output.c` supplies trusted boot, failure, exception and diagnostic
output independently of input ownership or application admission. It uses
the shared formatter and blocking UART primitives. The supervisor's
once-only degraded notice instead uses bounded nonblocking UART output.
Neither interface interprets input or exports formatted kernel output to
applications. Exceptional output may interleave; existing blocking trusted
output and synchronous EL1 hardware work retain their latency limitations.

EL0 `terminal [status]` reports copied handover/RX state and, with an
independent observation grant, exact owner identity. Public operations
never grant/revoke the terminal or consume a privileged command line.
Fixed development procedures use typed kernel mechanisms under their
catalogued preconditions, without a recovery interpreter.
