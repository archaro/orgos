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
requires the integrated procedure below.

## Integrated service acceptance

`terminal acceptance exit|fault|reset|midi|duplex [0|1]` extends the same
foreground coordinator. Both slots must be EMPTY. Every created instance
is recorded; unrelated retained evidence is preserved. Runtime_test reports
UNAVAILABLE. Existing test/ipc/api commands retain their behavior. Limits
are 60 seconds/60,000 cooperative steps and ten seconds for grant. Every
iteration performs at most one entry or pending service after USB/MIDI.
Nontrapping application code is not preempted.

Binary cases use the public API: after the readiness marker the owner
accumulates `41 00 0d 0a 7f 80 ff 1b`, checks counts/data/ordinary buffer
guards and sends `<BIN>` + those bytes + `</BIN>\r\n`. Test-only loops trap
on every attempt; they are not blocking kernel I/O or runtime helpers.

The owner's first real READ stays unclaimed while the peer executes.
Before the peer's first READ, a bounded advisory UART observation must see
queued owner input. It never consumes that input; empty observations return
to normal foreground service and the same cooperative deadline.
Actual peer calls exercise nonempty READ/WRITE, zero READ and empty WRITE
(EACCES/count zero), invalid READ storage (EFAULT before resource admission)
and NOP (success). Resumed C verifies guards/results. Trusted checks inspect
genuine claims, unchanged reply storage, the owner association and whole
owner backing/frame/lifecycle. The owner subsequently consumes the original
input; external framing detects leaked peer output.

A public NOP checkpoint records self-verification before backing becomes
ineligible for controlled copies. `exit` executes public EXIT with status
-73. Retained EXITED/reason/status, released claim, rejected resume and idle
mappings are checked before direct restart establishes a fresh READY
identity. `fault` executes the established text-store instruction: exact
store PC, entry FAR, ESR 0x9200004f, EL0 vector/mode/stack and ownership
observations are required. A sentinel BRK cannot pass. FAULTED admission
must reject until reset. No EXITED/FAULTED controlled copies are introduced.

Normal completion calls terminal_step without explicit revocation. Its
transition delta must prove automatic reclamation; an empty boundary can
complete it in that same step. Failure cleanup uses explicit revocation and
reports FAIL, never lifecycle evidence.

`reset` grants the original READY instance, then uses actual reset/admission.
Reconciliation is deliberately deferred only through the replacement's
first genuine claim within one bounded foreground invocation. The old
association must still exist, EL1 input stays disabled, and production IPC
must deny the replacement. Normal reconciliation resumes immediately.
Later entries let C verify the returned denial. No identity, ownership
record or saved context is fabricated.

`midi` polls for `done` after the binary response. `duplex` also starts the
existing port-2 generator for 600 messages at 100/s before handover. Both
need an armed automatic 600-message verifier with zero initial observations.
Read-only snapshots require 600 correct messages, progress spanning at
least five seconds and 100 actual ACK-phase application steps. Duplex also
requires COMPLETE/600 accepted, at least 500 after ACK polling begins.
Final totals alone are insufficient. USB completion and external MIDI
capture remain separate evidence.

Results follow reclamation with retained EXIT/fault observations, automatic
transition counts and overlap samples. Failure stage numbers are 0 grant,
1 owner, 2 peer, 3 replacement, 4 recovery. Phases are 40 marker, 41 input,
42 binary output, 43 checkpoint, 44 EXIT, 45 ACK, 50..55 peer calls/NOP,
56 peer completion. Only recorded instances are reset. Ordinary delimiter
recovery and separate UART overrun/ring-discard/guard counts remain intact.

The [integrated Pi/host procedure](higher-half-testing.md)
establishes new physical evidence. Static/native checks and prior focused
ownership/raw/API hardware confirmation do not substitute for binary,
lifecycle, live-peer and sustained MIDI runs. Closure is conditional on
successful developer execution of that procedure.
