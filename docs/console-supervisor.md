# Automatic console startup and recovery

The default `make` selects `CATALOG=console BOOT=console
FIRMWARE=production`. After memory, MMU, allocator, watchdog, IRQ and USB
initialization, the foreground coordinator admits the protected console in
the first eligible empty process slot. USB startup failure is nonfatal;
missing application execution prerequisites fail closed. Neither startup
nor recovery calls the EL1 editor. The EL0 banner leads directly to the
command prompt; no extra Enter is required on boot or replacement. Disable
local echo in the serial terminal.

`CATALOG=diagnostic BOOT=none` embeds the ordinary example without
admission. Catalogue inclusion does not start an image. The supervisor
explicitly looks up `APPLICATION_CONSOLE` when `BOOT=console`; missing
membership rejects at build time. `CATALOG=both` adds an independently
linked image without changing the supervisor's grants or restart policy.
Neither firmware environment contains a privileged interactive editor.
Development procedures retain their declared EMPTY-context and hardware
preconditions. `DIAG=none` permits either boot policy; console procedures
require automatic console startup. Other procedures require `BOOT=none`.

## Trusted boot policy

The native supervisor owns typed phases, outcomes, degradation reasons and
grant masks. System IPC encodes copied observations explicitly; wire values
do not define the supervisor's internal state or grant authority.

Admission returns a kernel-private exact process reference retained by the
supervisor. Grant assignment, terminal handover, entry, cancellation,
evidence reads and destruction use that same association. An unexpected slot
replacement causes degraded recovery without adopting or revoking the new
occupant. Slot zero has no special identity or inherent authority. Each
admission searches the configured table using the ordinary EMPTY predicate;
retained terminated and quarantined records are ineligible. Full capacity
or allocator failure degrades once without evicting another process or
bypassing cleanup. Catalogue presence alone does not enable console boot.

The fixed `console-peers` development procedure occupies slot zero and the
highest slot with ordinary diagnostic applications before console
admission. It preserves those peers while the supervised console operates
and recovers in another slot. See [structured observation
acceptance](process-observation.md).

`src/console_boot_policy.h` requires all eight independent grants on each
new console instance. Observation bits describe policy, not authority:

| Bit | Required authority | Existing trusted grant mechanism |
| --- | --- | --- |
| 1 | USB enumeration policy | `application_authority_grant`: `USB_POLICY` |
| 2 | Low-level memory/hardware observation | `application_authority_grant`: `OBSERVATION` |
| 4 | IRQ observation control | `system_irq_authority_grant` |
| 8 | Mapping audit instrumentation control | `system_audit_authority_grant` |
| 16 | MIDI automatic attachment policy | `application_authority_grant`: `MIDI_POLICY` |
| 32 | MSI servicing configuration | `system_msi_authority_grant` |
| 64 | Deferred USB hardware administration | `usb_hardware_authority_grant` |
| 128 | MIDI definition provisioning | `application_authority_grant`: `MIDI_PROVISION` |

Required and successfully assigned masks are both 255 in normal operation.
Admission, each independent grant and terminal assignment occur before the
first application entry. A required failure cancels only the exact
candidate instance, revokes partial grants through normal lifetime
termination and retains degraded state. There is no degraded read-only
boot policy. Ordinary process creation supplies no administrative
grants. Services check live instance authority independently of the image,
terminal and supervisor mask. USB/MIDI/MSI policy remains subsystem state
across console termination; grants and application resources do not.

## Bounded foreground progression

`console_session.c` consumes existing context, lifetime, authority,
resource and terminal mechanisms. It does not implement them. Phases are:

| Value | Phase | Next action |
| --- | --- | --- |
| 0 | IDLE | No automatic console selected |
| 1 | START | Wait for quiescent KERNEL ownership, then one admission |
| 2 | GRANT | Wait for the existing receive-epoch handover |
| 3 | EXECUTE | At most one resume and applicable syscall per outer pass |
| 4 | RECLAIM | Wait for terminated lifetime, complete cleanup and KERNEL |
| 5 | PACE | Wait at least 250 ms after safe destruction |
| 6 | DEGRADED | Retain evidence; continue normal subsystem servicing |

USB/MIDI service, lifetime reclamation and system control still precede
console progression. There is no recursive entry, scheduler or polling
wait inside the supervisor. Healthy execution adds copied identity/state
checks, with no extra timer read after the first entry. The original
mapping audits remain enabled. The outer 1 ms idle delay applies only
outside APPLICATION terminal ownership.

Termination immediately uses the existing owner to revoke authority. Before
destruction, the supervisor copies the original signed completion,
context/instance, native termination reason, timestamps and applicable
fault or watchdog records. Exact process destruction must still accept the
retained owner. Backing initialization, fresh identity and new grants are
then established through normal allocator-backed creation. A failed fresh
creation after destruction leaves the slot EMPTY; replacement is not one
transaction. No logical MIDI opens, verifier/generator state or SysEx
sessions are recreated. Accepted subsystem output is preserved; application
death proves neither transfer completion nor DMA quiescence.

Cleanup is authoritative even after a timeout. Pending native close,
SysEx cancellation or receive-epoch transition prevents destruction. Late
completion in DEGRADED does not resume automatic admission. Exact-instance
cancellation deferred by a competing claim is retried only after the
claim releases; a numeric slot alone never identifies a cancellation.

## Outcomes and recovery limits

`exit` and Ctrl-D return signed status 0. `restart` returns signed status
64 through the same startup EXIT path. Neither is unexpected. All other
nonzero signed statuses, contained faults, watchdog termination and other
trusted termination are unexpected. Execution/identity checks that fail
before an ordinary outcome stop recovery immediately. Kernel invariant
failures retain their existing fatal handling.

Three unexpected terminations within a rolling ten-second interval stop
replacement on the third event, before a fourth admission. Event time is
trusted termination observation, in microseconds. Age exactly ten seconds
is included. Normal completion/restart does not increment or erase this
window. Older events expire; total counters saturate rather than wrap.

Independently, three consecutive runs shorter than one second stop
replacement, including normal completion and restart. Runtime starts at
first application entry, excluding terminal acquisition. A run lasting at
least one second clears this short-run chain. Replacement has a minimum 250
ms delay after complete reclamation and successful destruction. Allocation,
admission or grant failure stops immediately and is never blindly retried.
Blocked handover/cleanup does not count as another admission attempt.

Each initial ownership wait, proposed terminal grant and post-termination
cleanup stage has a five-second deadline. This is a conservative recovery
policy above the ordinary millisecond receive-discard/foreground cycle,
not a measured hardware maximum or a promise of cleanup success. Continuous
input or uncertain native ownership may legitimately exceed it. Timeout
stops replacement without weakening the barrier. Target acceptance must
measure ordinary handover latency and test continuous traffic. A regressing
clock also stops recovery. There is no in-place supervisor reset operation.

Degradation stages one concise trusted notice in a fixed 384-byte buffer.
Later passes attempt at most 16 nonblocking UART bytes each; a full FIFO
retains the remaining suffix. No repeated notice or editor fallback is
produced. Other boot, exception and development output still uses the
existing blocking trusted UART facility and may interleave. Synchronous
EL1 hardware execution remains outside the application watchdog's bound.

## Input epochs

The existing terminal owner discards queued input and requires a hardware
empty observation before publishing APPLICATION or KERNEL. Continuous
input leaves handover pending. It never bypasses the boundary on timeout.
The replacement starts at its prompt immediately. Split CRLF is suppressed
normally. Exit/restart abandons the rest of its already consumed READ
batch. There is no additional application-side delimiter guard. Bytes
arriving after the kernel's new receive-epoch boundary are new input;
arbitrarily delayed old partial-line suffixes cannot be distinguished from
new commands. The kernel still discards queued old-epoch input and refuses
to complete handover without its existing empty observation.

## Retained observations

EL0 `supervisor [status|previous]` uses existing system endpoint 6.
`supervisor status` renders EXECUTE as RUNNING, GRANT as HANDOVER and
PACE as PACING. Required/assigned grants appear as `0xff/0xff` normally.
It reports mode, phase, degraded reason, exact current and
previous instances, grant masks, attempts, replacements, termination and
failure accounting, timestamps and current ownership/reclamation.
`supervisor previous` first discovers the retained identity, then requests
that exact full-width instance. It reports the signed completion and
applicable architectural evidence. Raw addresses/registers require the
independent memory-observation grant; metadata does not. Queries never
consume evidence or initiate cleanup, reset or admission.

Only one previous outcome is retained. A failed replacement's setup is
identified separately by current candidate, last launch result, grant
masks and degraded reason, preserving the prior executed fault/watchdog
record. There is no persistent storage across reboot. A stale expected
identity is rejected rather than silently returning another instance.

## Explicit development environments

```sh
make CATALOG=console BOOT=console FIRMWARE=development DIAG=foreground-profile
make CATALOG=console BOOT=console FIRMWARE=development DIAG=console-fault
make CATALOG=console BOOT=console FIRMWARE=development DIAG=console-watchdog
make CATALOG=console BOOT=console FIRMWARE=development DIAG=console-completion
```

Each line builds a separate trusted selection; install and boot it before
trying another. The profile automatically starts the normal console,
freezes after its configured window, and prints at the first safe KERNEL
interval on exit/restart. The three supervisor probes instead admit named,
fixed EL0 BRK, nontrapping spin or EXIT-zero workloads through normal
instance/grant/terminal paths. They reach the appropriate three-event
cutoff and print retained evidence. They accept no runtime program, test
address or crash command. Production excludes their payloads and helpers.

No firmware selection contains a privileged command interpreter or
interactive recovery environment. `DIAG=none` runs no procedure and admits
no console in development firmware. Select `foreground-profile` for the
ordinary automatically started console in a development image.

Degraded production has no interactive reset/control operation. Reboot is
the operator recovery. Native creation, destruction and resource mechanisms
remain available to trusted code and named fixed procedures; no UART input
invokes them. System observation publishes the current supervisor fields
in a 208-byte reply; no privileged editor state is present.

See [console operation](console.md), [fixed
procedures](development-diagnostics.md) and [build
verification](testing.md).

Historical architectural records follow the
[execution evidence contract](execution-evidence.md). Original-space
inspection and exact owner/entry attribution happen before restoration
and ownership loss. Retained reads use copied values, including mapping
outcomes and trusted continuation evidence, without revisiting old user
roots or backing. Invalid user PC/SP validation is evidence, not by itself
a kernel failure. These records never replace live MMU validation or
resource-reclamation barriers.

Degraded UART notices include the last launch code and assigned/required
grant masks. Launch code 12 means factory/identity resources unavailable;
13 means ownership/mapping/release corruption. Retained status distinguishes
these from recoverable entry preparation failure. No static fallback or
automatic retry follows these failures.
