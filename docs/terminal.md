# Trusted terminal ownership

`src/terminal.h` is a kernel-private, core-0 foreground interface. It
coordinates access to the existing UART receive ring and authorizes the
[console IPC endpoint](ipc.md#raw-console-endpoint). Applications can use
the [public console API](application-runtime.md#bounded-raw-console-api);
an interactive application is not implemented yet.
The UART driver remains a mechanism without application authority policy.

## States and authority

| State | Input authority |
| --- | --- |
| KERNEL | Ordinary EL1 editor, or its recovery delimiter guard |
| GRANT_PENDING | Neither ordinary consumer; proposed instance recorded |
| APPLICATION | Only the recorded live APPLICATION instance |
| RECLAIM_PENDING | Neither ordinary consumer; former association retained |

Initial zero state is KERNEL, without a recovery guard.
`terminal_get_info()` returns a copied state/context/instance snapshot and
a transition serial, wrapping modulo 2^64. No mutable record escapes.
`terminal_kernel_input_allowed()` observes KERNEL state only.

`terminal_request_grant(id)` accepts a request, not a completed grant.
It requires KERNEL, a trusted APPLICATION with a nonzero current instance,
READY or YIELDED state, no kernel execution failures, and its valid
existing user-memory environment. The context owner additionally supplies
`el0_context_foreground_quiescent()`: no active or borrowed transition,
serial EL0 diagnostic, or service claim on either context. This structural
observation alone does not validate mappings. In particular, target
user-memory readiness alone does not exclude a peer's service claim.
Rejected requests change no ownership, input or editor state.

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

`terminal_step()` is called after USB and bounded MIDI service, before
the ordinary editor. It does nothing during an execution transition,
serial diagnostic or foreground service claim. The association survives
legitimate RUNNING execution and READY/YIELDED/SYSCALL suspension. At a
quiescent foreground boundary, EXIT, FAULTED, reset, replacement, invalid
workload/environment or lost execution ownership triggers reclamation.
Returning syscall errors retain a live owner's association.

Trusted execution coordinators must reconcile after entry and syscall
service, after reset/restart and before selecting a terminal consumer.
The current main loop supplies that boundary; it does not automatically
execute any application. No lifecycle callbacks or presentation policy
are added to the context owner. Existing synchronous application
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
separate reclamation boundary; it never directly enables the EL1 editor.
An invalid proposed identity detected before the attempt also enters
reclamation without an immediate flush/retry.

Successful reclamation clears the association and publishes KERNEL. It
does not flush hardware TX or promise physical delivery: accepted output
can finish after ownership changes. Driver ring discards are separately
counted by `uart_rx_discards()`, not by the overrun counter.

## Editor recovery and output

`console_poll()` observes transitions before input and after command
dispatch. It resets logical length, overflow and CRLF state, leaving the
borrowed command buffer intact until its synchronous handler returns.
Only KERNEL can call the nonblocking receive primitive. A handler that
initiates a grant is not followed by an ordinary EL1 prompt.

Reclamation arranges one trusted notice outside `terminal_step()`:

```text
Terminal returned to EL1.
Press Enter to resume diagnostics.
```

The editor's recovery guard consumes at most one byte per poll, without
echo, buffering, tokenization or dispatch. CR or LF clears the guard and
prints one fresh prompt. LF immediately after CR is suppressed, preserving
CRLF behavior. `console_recovery_discards()` counts all guard-consumed
bytes, including its delimiter, modulo 2^32. These are intentional editor
discards, separate from driver ring discards and receive overruns.

Both handover and guard intentionally sacrifice type-ahead. The guard
prevents residual partial-line execution; it does not authenticate input.
Arbitrarily delayed complete lines can arrive after its delimiter.

Boot, diagnostics and exceptional output remain available. Routine
USB/MIDI service paths remain quiet. Exceptional kernel output may
interleave with application output. Existing blocking UART output can
still wait indefinitely on failed hardware. Bounded ownership work does
not guarantee absolute hardware execution time or preempt nontrapping EL0
code. Recovery notices themselves use trusted blocking output.

## Finite trusted diagnostic

`terminal status` reports ownership and editor-guard observations.
`terminal test [0|1]` requires an EMPTY selected slot, admits the existing
embedded APPLICATION, and requests ownership without executing it.
It reports GRANT_PENDING, then APPLICATION for five seconds, using the
ordinary foreground loop. It revokes automatically and resets only its
own unchanged instance after reclamation. Unrelated retained context
evidence is never overwritten. A pending grant is cancelled after ten
seconds; input must become quiet before reclamation can finish.

The diagnostic prints state changes, but offers no unrestricted grant
command. Reboot is not required after successful completion. See the
[Pi procedure](higher-half-testing.md#terminal-ownership-and-recovery).
`terminal ipc [0|1]` uses the acceptance application's private raw-call
mode. It requires the same EMPTY selected slot and completed grant, then
executes at most one application entry/service per foreground iteration.
Instructions precede handover; the application itself sends
`EL0 console IPC: READY` with CRLF. Send exactly `uart` without Enter.
READ accumulates bytes across calls; WRITE retries only its unaccepted
suffix. The resumed C application checks status, lengths, guards, decoded
counts and actual input. A final NOP suspends completion; the coordinator
never resumes its following BRK. It revokes/reclaims and reports PASS/FAIL
after handover, before the usual recovery guard. No application EXIT is
claimed by this test. Runtime_test firmware reports UNAVAILABLE.

The first real application NOP also establishes a genuine service claim
for a small production-table transport check using synthetic EL1 arguments.
Those cases cover zero-effect valid terminal calls, malformed shapes,
complete extents, full-width sizes/selectors, exact publication and echo.
They do not stand in for the subsequent actual application IPC exchanges.
Peer pages/frame/lifecycle are checked around every raw application step.
The test has 30,000-entry and 30-second foreground limits, plus the existing
ten-second grant limit. Limits cannot preempt code that fails to trap.
The coordinator stays quiet during measured byte-stream operations and
does not consume application input itself. Exact FIFO backpressure is
tested in simulation, not by imposing manual serial timing.

`terminal api [0|1]` uses the public console wrappers in a distinct mode.
Wait for `EL0 console API: READY`, then send `api!` without Enter. It shares
the grant, foreground limits, peer checks and recovery path above. Its
resumed application checks empty operations, returning errors and guarded
raw input in addition to marker output. The trusted checker records all
six empty/error requests through the public syscall bridge. Raw `terminal
ipc` coverage and its first-NOP transport cases remain independent. Both
exchanges are UNAVAILABLE in runtime_test firmware; linking console symbols
does not grant ownership or add acceptance modes to that application.

Native tests use production ownership/editor code with simulated UART and
lifecycle observations; they do not establish actual EL0 EXIT/fault
recovery or physical handover timing. That combined service evidence
remains for terminal-service acceptance.
