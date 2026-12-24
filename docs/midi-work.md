# Application MIDI verification and generation

The EL0 console owns one receive verifier and one paced output generator.
They use `<orgos/midi.h>` and `<orgos/time.h>` through public IPC clients.
Kernel USB/MIDI parser, queue, output, DMA and lifetime ownership remain
independent. No kernel operation starts, drains or configures these tests.

## Work cycle and presentation

One application work cycle is a call to `console_midi_work()`, reached:

- Before each console READ/editor batch of at most 32 input bytes.
- At a bounded presentation continuation: after 128 bytes of successful
  output progress, or four partial/zero-progress WRITE attempts, whichever
  comes first. Each attempt submits at most 128 bytes. A short final output
  is followed by the next editor-cycle checkpoint.

These are explicit application checkpoints, not arbitrary IPC traps. Other
MIDI/time/observation calls within a cycle do not recursively start another
cycle. Each cycle makes at most 32 automatic event-read attempts and one
due generator write. Background work never prints or dispatches commands.
The kernel continues ordinary servicing between synchronous application
calls. No scheduling, thread, timer callback or general job system exists.
While the application owns the terminal, the foreground loop immediately
returns to USB/MIDI servicing after each application trap. The one
millisecond idle delay applies only when the application does not own the
terminal; no privileged editor is polled. Each pass still performs its
reclamation, control and
execution checks; this does not add extra resumes within a pass.

Formatting and command dispatch remain synchronous. Presentation checkpoints
let background work proceed during lengthy observations or partial writes.
No policy mutation occurs before complete argument parsing. Status uses
application-private presentation snapshots so a checkpoint cannot tear its
result fields. Shared cycle metrics are separate live observations. Manual
drain is itself bounded to 64 reads and does not recursively run background
work during its read loop. Exit/error returns to the trusted lifetime owner.

The console selection uses size optimization within the existing static
128/32/16/4 KiB capacities. Large observation frames are separated from port
command dispatch; receive and transmit temporary stacks are separate call
branches. Compiler stack-usage evidence must be reassessed when changing
formatters, callbacks or client frames. Target high-water is not established
by host execution, and stack capacity is not increased.

## Resource and start contracts

Use logical ID selection only when exactly one owned resource matches.
Otherwise select `resource R`. Every run pins public resource, logical ID,
definition serial, original generation, cable and direction. It never opens
or follows a replacement. Routine permission checks use the owner snapshot,
including original versus current serial/generation/binding and native
validity. A closed/missing/replaced resource is STALE RESOURCE; an unbound
original generation is DISCONNECTED. DATA_LOST and other native failures
remain explicit terminal failures. A failed IPC/codec outcome is distinct
from a service failure and never authorizes speculative output replay.

Start additionally requires `memory-observe`, preserving the authority for
whole-device observations. Subsequent reads/writes/permission checks need
only the owner's ordinary live resource rights. Revoking observation
permission alone does not cancel an already armed activity.

Endpoint 7 selector 28, RESOURCE_READINESS, is a reusable non-consuming
resource observation. It requires both live exact ownership and the existing
memory-observation grant. It performs no open, close, read, flush, write,
claim acquisition or hardware wait. Its request is exactly one nonzero u64
resource ID. The reply is exactly 80 bytes: u32 service result at offset 0,
canonical u32 association-valid at 4, then nine little-endian u64 slots:

```text
resource, logical port, original serial, original generation, cable,
direction, native validity, ready boolean, native observation duration us
```

Unknown/stale IDs return STALE with zero payload; peer IDs return transport
EACCES. Insufficient capacity returns ENOBUFS, malformed requests EINVAL,
unknown/high-bit selectors ENOSYS. Valid means the owned association was
observed, independently of native validity or readiness. Native failures
produce valid association evidence with ready=0. Existing result codes and
selectors 0..27 are unchanged. No native token, private peer association,
payload or device-wide queue count is disclosed.

IN readiness requires the original valid opened/bound resource, matching
opened generation, attached parser, zero device-wide parsed queue depth and
pending ABORTs, zero definition-wide retired events across open tokens, and
zero receiver FIFO/staging. Other cables' queued events also block start.
OUT readiness requires original valid output, no shared queued/in-flight
output and no device-wide SysEx claim. These are the former native start
preconditions, without weakening or destructive preparation. There is no
atomic guarantee against input arriving after readiness and before arming.
The external sender must remain silent until ARMED.

## Receive verifier

```text
midi port verify start ID COUNT [auto]
midi port verify start resource R COUNT [auto]
midi port verify drain [1..64]
midi port verify status
midi port verify stop
midi port verify reset
```

COUNT is 1..4294967295. Every consumed event advances the one-based count.
Expected bytes are BF 66 VV (channel 16, CC 102), starting VV=0 and cycling
0..127. Realtime, SysEx and other events are counted and compared rather
than silently filtered. The first mismatch retains one-based position,
expected value, actual type/payload and original resource/serial/generation/
cable/retirement provenance. Counters never wrap; exhaustion freezes failure.

Manual drain defaults to 64 attempts; explicit limits are 1..64. EMPTY ends
the drain normally. Automatic mode rejects manual drains while running and
continues checking for extras after the expected count. Exact count alone
remains RUNNING in automatic mode. Mismatch or excess count reports FAIL,
even while still armed. Stop validates the pinned resource and freezes
without consuming another event: exact count plus zero mismatches is PASS,
short count INCOMPLETE. The sender must have finished and the receive path
must have drained before stop; stop does not establish those facts.

Manual exact-count PASS has the weaker original meaning: more events may
still arrive. Terminal validity/read/client failures freeze the run. Native
DATA_LOST may be detected by the pre-drain validity check before reading an
accepted prefix; use ordinary public reads for general loss recovery.
Stopped/failed results remain frozen until explicit restart/reset. A valid
new verifier start can replace an old run after the same empty checks.
Stop/reset never closes resources or discards input. Reset forgets only
application policy, not subsystem queues or binding history.

## Paced generator

```text
midi port generate start ID COUNT RATE
midi port generate start resource R COUNT RATE
midi port generate status
midi port generate stop
midi port generate reset
```

COUNT is 1..4294967295, RATE 1..1000 messages/s. Pattern is BE 67 VV
(channel 15, CC 103), starting VV=0 and cycling 0..127. The first write is
due after `ceil(1000000/RATE)` microseconds from start. Every cycle checks
original resource validity before considering the deadline, even at low
rates. One due message can be attempted per cycle. Acceptance advances the
sequence; the next deadline uses the public time observation after that
acceptance. Delay never accumulates credits or produces a catch-up burst.

Definite QUEUE_FULL preserves the message/value/count, increments the
backpressure counter, and returns to ordinary work. Invalid resources,
other terminal service outcomes, indeterminate IPC replies and time-client
failure freeze FAILED. There is no automatic replay after an unknown write
outcome. A confirmed acceptance is counted even if the later time query
fails. Arithmetic exhaustion/backwards or wrapped time fail closed. Invalid
start/time arithmetic leaves the previous run intact.

COMPLETE means all requested messages were locally accepted. CANCELLED is
explicit stop with a still-valid resource; other terminal outcomes are
FAILED. Accepted count, elapsed time, requested/achieved rate, backpressure,
terminal result and failure evidence freeze after termination. Elapsed and
achieved rates are meaningful only with timing valid=1; failed timing can
retain a last-known partial interval. Reset/start does not retract accepted
output. A running generator must be stopped/reset before restarting.

## Interactions, metrics and lifetime

During a running verifier, direct console reads of the same exact resource
are rejected, including manual verifier mode. During running generation,
direct short writes and SysEx BEGIN on that resource are rejected. These
are console-local conflict checks, not kernel authority. Independent owned
resources remain usable. Close is allowed and terminates the pinned run at
its next validity check. A device-wide claim acquired through another cable
can still make native generator output fail; ordinary native exclusion is
unchanged. Other applications cannot act through the console's IDs.

Simultaneous verification and generation use distinct valid resources.
Neither policy owns native permissions or claims. On exit/fault/watchdog,
application state disappears with the instance; existing trusted resource
cleanup releases actual MIDI permissions/SysEx ownership. Replacement
admission scrubs private writable backing and does not inherit old policy.

Status reports shared active-epoch work cycles, maximum sampled gap and
maximum sampled cycle span. An epoch starts when activity is armed from
background-inactive state; manual-only verification has no automatic
cycles. Timing is public monotonic elapsed time, including intervening
kernel servicing, not uninterrupted EL0 CPU time. Failed samples invalidate
these observations. Samples exclude the unsampled entry and return tails
of the time queries; they do not bound the complete cycle. The cycle
counter saturates at u64 maximum. Measurements add IPC work themselves.
Requested output rate is an upper pacing target, not guaranteed throughput.
Local acceptance, USB completion, losses and independent external reception
must be measured separately. Foreground hardware/UART stalls and per-call
IPC costs remain latency debt. No hard real-time guarantee follows.

## Privileged retirement

Native verifier/generator code, policy state and foreground calls are
removed. Native console port setup, copied-event formatting and handle/
SysEx arrays are also removed. Direct USB/receiver/DMA development fixtures
are selected explicitly in development firmware; authoritative native MIDI
services and normal USB servicing remain production mechanisms. See the
[development catalogue](development-diagnostics.md).

## Private implementation boundaries

`midi_commands.c` owns MIDI routing and parses the port prefix once.
Work and I/O handlers return an explicit UNHANDLED result when another
handler owns the grammar; management supplies the final port-usage fallback. Resource selection and MIDI result
presentation live in `midi_common.c`, independently of those handlers.
Logical port/cable bounds are distinct from public resource/session table
capacities. MIDI byte syntax uses the shared application argument helper.

Live policy and presentation snapshots remain separate. A private mismatch
record retains only displayed provenance and payload; public event validity
and timing fields remain available through the MIDI API. Expected mismatch
values derive from the saved position. Frozen generator elapsed time uses
its retained last timestamp, which stops changing on completion/failure.
The nonrecursive work cycle performs no presentation callbacks.
