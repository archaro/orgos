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
| KERNEL | No application; explicitly enabled development editor only |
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

`el0_context_reclaim_step()` calls `terminal_step()` after USB and bounded
MIDI service, before the ordinary editor. It does nothing during a transition,
serial diagnostic or foreground service claim. The association survives
legitimate RUNNING execution and READY/YIELDED/SYSCALL suspension. At a
termination boundary, EXIT, FAULTED or trusted cancellation immediately
revokes matching permission and initiates reclamation, without UART work.
Foreground reconciliation also detects invalid environment or ownership.
Returning syscall errors retain a live owner's association.

Trusted execution coordinators must reconcile after entry and syscall
service, after reset/restart and before selecting a terminal consumer.
The main loop supplies that boundary and explicitly launched console
execution (described below). Execution policy and presentation remain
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
separate reclamation boundary; it never directly enables the EL1 editor.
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

## Explicit development editor and output

The editor is initialized/polled only with trusted
`FIRMWARE=development DIAG=none RECOVERY=on`. Production uses automatic
[console supervision](console-supervisor.md), even after degradation.

`console_poll()` observes transitions before input and after command
dispatch. It resets logical length, overflow and CRLF state, leaving the
borrowed command buffer intact until its synchronous handler returns.
Only KERNEL can call the nonblocking receive primitive. A handler that
initiates a grant is not followed by an ordinary EL1 prompt.

Reclamation arranges one trusted notice outside `terminal_step()`:

```text
Terminal returned to EL1.
Press Enter for recovery.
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
not guarantee absolute hardware execution time. The application watchdog
can interrupt nontrapping EL0 execution; it does not bound EL1 execution.
Recovery notices themselves use trusted blocking output.

## Console reporting

EL0 `terminal [status]` reports handover state, public receive-epoch counts
and, with observation permission, exact owner identity and reclamation.
EL1 `terminal recovery` reports only the temporary editor delimiter guard
and guard-consumed byte count. Neither observation grants authority or
alters input; editor policy is absent from the permanent service ABI.

The kernel-private ownership API remains available to trusted foreground
callers. The diagnostic application does not request terminal access.

## Application console execution

Normal production starts context 0 automatically. Deliberate development
recovery permits `terminal console [0|1]` with the independent grant words
listed in the [console reference](console.md); the default manual launch
has no administrative grants. The ordinary diagnostic application cannot
be launched as an interactive console. Build identity selects boot policy,
never service authorization.

`console_terminal.c` parses the EL1 terminal command and reports launch errors
returned by the kernel-private `console_session.h` interface. `console_session.c`
owns trusted launch and foreground execution policy independently of command
parsing. It requires KERNEL ownership, foreground quiescence and an
EMPTY slot before ordinary application admission. EXITED/FAULTED evidence
requires explicit `el0ctx reset <id>`. The coordinator records the admitted
nonzero instance and requests a normal grant. A rejected request resets only
that newly admitted instance after checking identity, without discarding input.
An accepted request always uses normal reclamation on subsequent failure.

The optional exact, case-sensitive `usb-policy` word requests only USB
automatic-enumeration policy control for this live instance. It may appear
alone or after the context ID. Duplicate/unknown options, invalid IDs and
trailing arguments reject before admission; `usb-policy 1` is invalid. The
separate `memory-observe` option requests detailed address/register
observations on endpoints 4, 5, 6 and 7. It confers no memory-access
permission or USB authority. Independent `irq-control` and `audit-control`
options grant only their named endpoint-6 control domains. Independent
`midi-policy` and `msi-control` options grant only MIDI automatic
attachment and MSI servicing configuration respectively. Established
subsystem policy persists after the requester exits; these options are not
observation grants. `usb-hardware` independently authorizes bounded USB
hardware request adoption and exact-owner result acknowledgement. It
confers none of the policy or observation permissions. Queued requests
cancel on instance revocation; started work stays USB-owned. See
[USB hardware requests](usb-hardware-requests.md). `midi-provision` grants
logical-definition creation/removal and restricted shared transition dequeue,
without resource-owner permission or MIDI attachment/USB/observation control.
Its matching authority is revoked by the application-independent owner;
MIDI resource cleanup separately gates reuse. See
[public MIDI resources](midi-resources.md) and
[SysEx cancellation](midi-io.md). Distinct options follow
the optional ID in any order;
observation permission grants neither control domain. Duplicate and unknown
options reject before admission. Memory grant failure resets only that
fresh admission and revokes any grants already attached to it, without
starting a receive epoch. Termination/reset and replacement revoke the
matching observation grant independently of this console coordinator. See
[memory authority](memory-information.md). After admission, the coordinator
obtains the trusted instance, grants each requested independent permission,
then requests terminal ownership. No EL0 entry before successful grant
requests. A failed USB grant resets only that new admission; terminal-
request failure revokes its matching USB grant and uses instance-checked
admission cleanup without touching RX. These failures have distinct launch
results. Once terminal handover was accepted, failures use normal
reclamation.

`usb_policy_authority.c` owns exactly one context/nonzero-instance grant,
without a second permission flag in the session coordinator. Grant admission
requires quiescence, READY/YIELDED APPLICATION state, no kernel failures and
a valid user-memory environment. It obtains the instance from trusted context
observations. Existing live grants, including the same instance, reject
replacement. Stale records are reconciled before admitting a new grant.
Explicit revoke matches both ID and instance, so old cleanup cannot revoke
a replacement instance. No application or new interactive grant API exists.
The domain uses the shared trusted `instance_authority` association helper;
it retains separate USB-specific grant and syscall-authorization policy.

Every SET independently checks current APPLICATION syscall eligibility and
the matching recorded instance. EXIT, fault, reset, replacement and integrity
failure immediately make permission unusable, even before reconciliation.
The lifetime owner explicitly revokes the matching grant at termination
and successful reset/replacement. Bounded stale reconciliation remains
defensive and runs only while quiescent. READY/YIELDED and valid suspended
SYSCALL associations remain live. Cleanup neither resets contexts nor loses
retained fault evidence. Session cancellation requests trusted instance
termination through the same owner as normal completion and faults.
Terminal revocation itself does not generally revoke an independent USB
grant. Read-only services need no USB grant. No authority path restores the
global USB policy on completion, reset or revocation.

Its session phases distinguish pending grant, execution, reclamation and
finished reporting; terminal authority remains solely in `terminal.c`.
Each loop observes the kernel and services USB/MIDI, reconciles terminal
ownership, then permits at most one `syscall_resume()` entry with its
applicable syscall service. Entry requires matching context/instance and
APPLICATION ownership, READY/YIELDED state and the existing eligible execution
environment. Console IPC still independently checks the terminal authorization
predicate. Reconciliation follows entry/service; there is no handler re-entry.
The 1 ms idle delay applies outside APPLICATION ownership only.

The client prints an EL0 banner and immediately prints `OrgOS> ` using
public READ/WRITE calls.
Its application-local editor accepts up to 255 printable ASCII characters in
one 256-byte line buffer. Tab becomes one space. Backspace and DEL delete the
last character with `\b \b`; deletion from an empty line produces no output.
CR or LF completes a line, including empty and whitespace-only lines. An
immediately consecutive CRLF pair completes only once, even across reads.
Each completion prints explicit CRLF and exactly one new prompt if the session
continues.

The 256th acceptable character is rejected, marks overflow and rings one bell.
Further ordinary characters are ignored. Backspace or DEL deletes one visible
character, emits the normal erase sequence and clears overflow; editing and
line completion then work normally. Rejected bytes were never stored or echoed
and are not restored. Refilling the buffer and overflowing again rings again.
Without correction, a terminator prints `Input line too long; command discarded.`
and resets the editor without dispatching the truncated line. The following
line starts normally. Thus only an explicit deletion makes an overflowed line
eligible for execution again. This EL0 correction policy differs from the EL1
fallback editor: EL1 overflow remains sticky until Enter and cannot be cleared
by deletion. The editors intentionally own their policies separately.

`editor.c` owns editing state without I/O. Its LINE event exposes a valid
NUL-terminated buffer, borrowed until the next editor feed. `main.c` flushes
preceding presentation and calls `console_command_dispatch()` synchronously.
`commands.c` splits the command word in place and dispatches the argument
remainder. No pointers survive dispatch. Command output is flushed before the
editor buffer is reused. CONTINUE produces one prompt; EXIT flushes and returns
zero from main without another prompt or processing further bytes in that READ;
OUTPUT_ERROR returns status 1 without retrying ambiguous output. No command
queue, editor mutation by handlers or independent lifecycle mechanism is added.

READ requests up to 32 bytes and processes exactly the returned count in order.
Presentation uses a 128-byte staging buffer to coalesce echo, erases, bells
and prompts. It flushes when full, before line consumption, before the next
READ and on exit. Successful partial WRITE retries only its remaining suffix;
zero progress retries through another IPC suspension. An unsuccessful WRITE
stops retries and returns status 1; unsuccessful READ returns 2. All individual
requests remain within the 256-byte IPC limit.

Ctrl-D (0x04), retained as an alternative to `exit`, returns zero through
reusable startup and EXIT, regardless of current line length or overflow.
It does not deliver incomplete input. Pending earlier presentation is
flushed first (WRITE failure still returns 1), and later bytes from the
same READ are intentionally abandoned. This application-side abandonment
concerns already-consumed bytes only. Other bytes can remain in the UART
path or arrive later: normal handover discards queued ring bytes. The
replacement application starts at its prompt immediately; only an
explicit development editor applies an additional delimiter guard. Input
arriving after the kernel receive-epoch boundary is new input and cannot
be authenticated as belonging to a previous sender. Driver discard
counters, development guard discards and actual ring overruns describe
different events. An externally submitted multiline sequence does not
prove a single READ batch.

Unsupported controls and high-bit bytes are ignored. There is no cursor
navigation, insertion, history, Unicode/multibyte editing or escape-sequence
recognition. Ignoring ESC does not discard an entire sequence: printable
suffix bytes such as `[A` are ordinary input. The local `help`, `echo`,
`context`, `uptime`, `usb auto [status|on|off]`, `memory`, `fdt memory`,
`physmem`, `page`, system/hardware observations and `exit` are described in
the [console guide](console.md#el0-local-commands). Time and USB status use
public services independently of terminal authority. Commands do not expose EL1
handlers or forward unknown lines to EL1.

Normal EXIT immediately revokes permission and initiates terminal
reclamation. Automatic supervision preserves original signed completion,
fault or watchdog evidence before normal reset. Fresh admission occurs
only after complete native cleanup and KERNEL ownership. `exit`/Ctrl-D use
status 0; `restart` uses status 64. No production path returns to the EL1
editor. The separate explicit development session retains manual reset and
relaunch semantics.

Continuous input may leave terminal transitions pending indefinitely in
the ownership mechanism. The automatic supervisor stops recovery after a
five-second blocked stage without bypassing ownership. A fresh application starts directly at its prompt without an additional
delimiter guard. Input arriving after the kernel receive-epoch boundary is
new input; delayed old partial-line tails cannot be authenticated. See
[recovery policy](console-supervisor.md).

Trusted exceptional output can interleave. Selection remains static; the
raw terminal endpoint is an EL1 service, not an independent process.
