# Console diagnostics

The UART console runs in the high EL1 foreground loop. `help` lists the
command families. Invalid syntax prints usage without performing the
requested operation. Diagnostic programs are fixed and bounded; these
commands are not a shell, process loader or general fault-recovery API.

## Implementation boundaries

`console.c` owns UART line editing and top-level command registration.
`console_output.c` and `console_output.h` supply trusted blocking UART
output independently of that editor and dispatcher. Boot, panic and
subsystem failure output can use them without command interpretation.
Memory/firmware, serial EL0, cooperative contexts, kernel
state, PCIe and DMA handlers live in their respective console modules.
`console_terminal.c` provides the EL1 terminal command front end;
`console_session.c` owns trusted console launch and foreground coordination.

`console_args.h` distinguishes word-prefix parsing for commands with
arguments from complete-subcommand matching. Complete matches commit the
input cursor only after validating the end. A malformed suffix cannot
fall through to another diagnostic or mode change.

MIDI diagnostic dispatch remains in `console_midi.c`. Verification and
paced generation run in the EL0 application through public clients, with
32 automatic reads and one due write per explicit work cycle. Native port
setup and its copied-event formatter are diagnostic-selection-only inputs.
See [application MIDI work](midi-work.md) for checkpoints and pinned IDs.

USB family/test routing is in `console_usb.c`, controller/hub inspection
in `console_usb_diag.c`, and generation-specific enumeration, recovery,
transfer and lifecycle views in `console_usb_devices.c`. Direct transport
tests remain in `console_usb_midi.c`. Private USB helper declarations do
not change subsystem ownership or make recovery unconditional.

`terminal console [0|1] [usb-policy] [memory-observe] [irq-control]
[audit-control] [midi-policy] [msi-control] [usb-hardware]
[midi-provision]` launches the console;
see [terminal ownership and recovery](terminal.md#explicit-cooperative-console).
The EL0 editor accepts 255 ASCII characters, converts Tab to a space, and
supports Backspace/DEL, CR/LF and split CRLF. At overflow, further ordinary
characters are rejected. Backspace/DEL deletes one visible character and clears
overflow so editing can continue; Enter without correction discards the line.
Ctrl-D returns to EL1 even during overflow. Input is read
in batches of up to 32 bytes and output is coalesced locally. Cursor keys,
escape sequences and Unicode are unsupported; printable escape suffixes remain
ordinary input. Complete lines are dispatched synchronously by the application.
EL1 remains the privileged diagnostic command interface. Its overflow policy
remains sticky until Enter; the EL0 editor's explicit deletion recovery does
not change EL1 editing.

## EL0 local commands

| Command | Behaviour |
| --- | --- |
| `help` | List local commands and descriptions from the actual command table |
| `echo [text]` | Print the literal argument remainder followed by CRLF |
| `context` | Query the public syscall and display the trusted full-width context ID |
| `uptime` | Display elapsed days/hours/minutes/seconds via the time service |
| `usb auto [status|ports|on|off]` | Scheduler status, cached decisions, existing policy |
| `usb [state|events|topology [detail]|devices]` | Controller and logical discovery |
| `usb enumstate record N` | Incarnation-qualified attempt evidence |
| `usb hubirq` / `usb hubports cached` | Retained receiver / cached notification evidence |
| `usb enumerate port N` / `usb recover G` | Adopt hardware request with independent `usb-hardware` grant |
| `usb hubports` / `usb lifecycle port G` | Adopt per-port live hardware refresh requests |
| `usb requests` / `usb request status\|timing\|ack PORT ID` | Retained discovery, outcomes, timing and acknowledgement |
| `usb changes [status|dump]` | Bounded non-consuming retained history |
| `usb resources` / `usb transfers G` | Capacity and restricted ownership |
| `usb recover status G` / `usb lifecycle status G` | Passive eligibility/progress |
| `usb test midiin status G` | Passive transport receiver statistics |
| `midi port list` / `midi port status ID` | Definitions and own resources |
| `midi port bind ID in\|out G C` / `midi port clear ID` | Provisioning grant |
| `midi port open ID` / `midi port close ID` | Own logical permissions |
| `midi port resources` / `midi port resource R` | Recover/inspect own IDs |
| `midi port close resource R` | Release one exact retained incarnation |
| `midi port read ID` / `midi port write ID hh ...` | Own MIDI I/O |
| `midi port sysex ...` | Own bounded sessions; see [I/O](midi-io.md) |
| `midi cleanup CTX INSTANCE` | Memory-observation grant; aggregate only |
| `midi port change ID` | Current binding; shared history is not consumed |
| `midi port dequeue ID` | Provisioning-authorized shared history dequeue |
| `midi auto [status|detail|on|off]` | Aggregate attachment policy; independent mutation grant |
| `midi rx status G` / `midi input status G` | Restricted receiver/cable counts |
| `midi output status G` / `midi output losses` | Acceptance, confirmation and loss |
| `memory` | Cached startup and public aggregate memory information |
| `fdt memory` | Firmware inventory; detailed records require a grant |
| `physmem` | Processed inventory; detailed records require a grant |
| `page` | Live allocator geometry and authoritative counts |
| `fdt [dma]` | Cached metadata and firmware DMA description |
| `cache` | Cache geometry and authorized register values |
| `irq [arm|clear|status]` | IRQ/watchdog counters, evidence and narrow control |
| `el0ctx status [0|1]` | Execution, lifetime and reclamation observations |
| `terminal [status]` | Handover/RX evidence and authorized owner identity |
| `kmap [audit [status|start|stop]]` | Mapping geometry and global audits |
| `pci [dma|interrupts|msi [irq|mode [on|off]]]` | PCIe/MSI observations and authorized MSI mode |
| `exit` | Return zero from main through normal EXIT and EL1 recovery |

Command names match exactly and case-sensitively: `HELP`, `hel` and `helpful`
produce `No such command.`. Leading whitespace and all whitespace separating
the command from its argument remainder are skipped. Empty/whitespace-only
lines produce only a fresh prompt. `help`, `context`, `uptime` and `exit`
accept trailing whitespace but reject other arguments with `Usage: <command>`;
usage and unknown commands leave the session running.

`echo` preserves internal and trailing spaces after the initial separator.
Quotes and backslashes are literal; there is no quoting, escape processing,
expansion, chaining, redirection, pipes, globbing or argc/argv parsing. `echo`
with no text prints an empty line. Commands use explicit CRLF and the existing
128-byte presentation staging buffer, including output larger than that buffer.

`context` displays `Execution context: 0` or `1` for the selected live context;
zero is valid. A syscall error displays `Context identification failed.` without
printing an unverified identity. No launch argument or memory address supplies
this identity.

A valid `exit` flushes output, prints no further EL0 prompt and stops
processing later bytes in the same input batch. Ctrl-D remains an
independent completion control, including during overflow. Reclamation and
the Enter recovery guard are unchanged; retain the completion notice before
reset. Detailed context inspection is available from another explicitly
launched EL0 observer instance.

`uptime` uses `orgos_get_uptime()` and formats whole seconds locally, for
example `OrgOS uptime: 2h 14m 36s` or `OrgOS uptime: 1 day, 2h 14m 36s`.
The origin remains OrgOS startup across application launches. Permission
denial, unavailable service/operation and other query errors have distinct
messages and leave the interpreter running when presentation succeeds.
No unverified value is printed; output failure retains OUTPUT_ERROR.

The table and handlers live in application-local `commands.c`; they use the
existing output callback and public runtime. Shared-source formatting uses
the checked sink interface, stopping on presentation failure and preserving
COMMAND_OUTPUT_ERROR through the existing session exit path. The 128-byte
application staging buffer still owns batching and final flush. Argument
helpers in application-private `args.h` match complete tokens/subcommands
and check decimal/hexadecimal overflow without privileged dependencies.
The trusted EL1 uptime command
remains available through the same authoritative timer mechanism. Unknown
commands are never forwarded to EL1.

`usb auto` and `usb auto status` use the same public read-only USB status
client, displaying enabled/pending flags, uint32 counters and the last
counted result, or `Last result: none` when invalid. Pending is scheduler
bookkeeping rather than a hardware-busy indication. All formatting is local
with CRLF. Leading/trailing whitespace is accepted; words match exactly
and case-sensitively. Malformed policy syntax makes no mutation call.
Permission denial, unavailable service and query errors have distinct
messages and leave the session running when presentation succeeds.
[USB and MIDI observations](usb-midi-observations.md) describe the expanded
EL0 command inventory, disclosure boundaries and cached versus live views.

`usb auto on` and `usb auto off` use the public setter. They require the
entire exact subcommand: `on extra`, `off status`, `onward` and `ON` produce
usage without a mutation call. Ordinary launches receive `USB policy
permission denied.`; an explicit `usb-policy` launch may change the policy.
Both launch forms use the same application image. No local permission flag
substitutes for kernel authorization. Success prints
`USB auto enumeration: ON` or `OFF`, without claiming enumeration completion.
Unavailable operations and other failures have distinct messages and leave
the interpreter running when output succeeds. Failure does not promise that
policy is unchanged; use an explicit status query if needed. No retry or
compensating mutation is automatic. Successful policy persists after exit.

## UART interfaces and receive accounting

`src/uart.h` supplies trusted kernel interfaces; applications do not link
against the driver. Core 0 runs one foreground receive consumer and
serialised output producers. The EL1 console is the only foreground
receive consumer when KERNEL owns the terminal. Authorized console IPC is
the receive consumer during application ownership. IRQ handling alone reads
the hardware receive data register and publishes bytes into the existing
256-byte ring, with 255
usable entries. A full ring drops incoming bytes, retaining queued order.

`uart_try_getc(uint8_t *value)` returns false for NULL or an observed empty
ring without changing the destination or consumer index. Otherwise it
returns the oldest complete unsigned byte and advances the consumer once.
It never waits. Input can arrive immediately after an empty observation.


The IRQ stores a payload and executes `dmb ish` with a compiler memory
barrier before publishing the producer index. The consumer observes that
index, executes `dmb ish` before reading payload, then another before
publishing the advanced consumer index. This orders publication, payload
access and slot reuse under the single-core IRQ/foreground model; it is
not a portable SMP queue.

`uart_try_putc(uint8_t value)` observes TXFF exactly once. Full returns
false without writing; otherwise it writes the raw unsigned byte and
returns true. It does not translate LF, poll, retain bytes or establish
physical transmission/external delivery. `uart_putc(char)` converts through
uint8_t and repeatedly tries until accepted. Trusted blocking output
can wait indefinitely when UART progress is unavailable. Console
CRLF conversion and input editing remain above these raw primitives.

`uart_rx_discard_pending()` is a trusted foreground mechanism, not a
terminal ownership operation. It uses the existing kernel IRQ helper to
save DAIF and briefly mask all exception classes. It snapshots both ring
indices, advances only the consumer to the producer, and counts exactly
that queued extent. A compiler barrier and `dmb sy` order this discard
before one hardware RXFE observation. It restores the original DAIF,
including an already masked IRQ, and returns the observed empty flag.
It never reads hardware receive data, clears interrupt conditions, resets
the producer or loops waiting for quiet input.

True is a possible handover boundary; later arrivals are a subsequent
receive epoch. False means hardware input remains pending, so a future
caller must allow IRQ/foreground progress before trying again. Continuous
traffic can prevent an empty observation. An IRQ after mask restoration
can append data before the function returns, including after true.
The [terminal ownership coordinator](terminal.md) uses this mechanism for
bounded handover. No command exposes unrestricted raw UART discard.

`uart_rx_overruns()` counts software-ring incoming drops.
`uart_rx_discards()` separately counts intentionally discarded software
bytes. Both are unsigned 32-bit observations wrapping modulo 2^32. Neither
counts unmeasured hardware receive losses; a nonempty hardware observation
does not count those bytes as discarded. `irq` reports both counters.

Nonblocking calls bound driver work, not absolute elapsed time or hardware
health. The existing RX IRQ still drains until hardware RXFE without an
iteration limit. Native simulation cannot establish physical UART timing,
interrupt delivery or AArch64 memory-ordering correctness.

## Kernel execution and interrupts

Trusted EL1 diagnostics and controls:

```text
kmap test
svc
uptime
el0
el0ctx start <0|1> [fault|cross|alias]
el0ctx application start <0|1>
el0ctx resume <0|1>
el0ctx reset <0|1>
usermem test
syscall test
ipc test
ipc integration
terminal recovery
terminal console [0|1] [options...]
watchdog [status | test <0|1>]
```

EL0 `kmap`, `kmap audit`, `irq`, `el0ctx status` and `terminal status` use
[system information](system-information.md). Observation permission and
IRQ/audit control permissions are independent. IRQ arming reports acceptance
then completion; no operation silently runs during a service claim.

Context status reports execution state separately from instance lifetime
and reclamation. Termination revokes grants immediately; reset and direct
replacement reject PENDING/BLOCKED cleanup without changing identity,
evidence or backing. See [instance lifetime](instance-lifetime.md).

`watchdog status` reports trusted timer configuration and counter samples.
The fixed `watchdog test <id>` requires both slots EMPTY, idle/quiescent
execution, IRQs enabled and KERNEL terminal ownership. It probes real timer
delivery, enters a nontrapping APPLICATION fixture, verifies timeout and
pending reclamation gates, then retains timeout evidence. Normal terminal
reclamation and the recovery guard follow. This exposes no general test
execution service. See
[watchdog acceptance](testing.md#execution-watchdog-checks).

- `kmap test` runs the nested high C/stack probe once, prints decimal
  result 42 and the three observed PCs/SPs with hardware translations.
  It audits RAM geometry and probes the first/last page of every bank and
  adjacent pages using hardware translation instructions, without target
  loads. Expected RAM, Device or absent coverage comes from the inventory.
  It also inspects application mappings on every occupied immutable and
  private writable page, unmapped capacities/guards, and high/physical
  aliases. Descriptor-copy rejection and full writable-backing scrub/reuse
  checks retain the production descriptor unchanged. Backing/admission
  checks require both contexts EMPTY; they never reset unrelated workloads.
- `svc` performs the exact EL1 trap/context test once and reports both
  register preservation and verified high vector/C-handler/stack evidence.
  A zero register mismatch mask alone does not establish the latter.
- `uptime` reads elapsed system time.
- `el0` is the serial calculation, privilege and memory-isolation test;
  `el0ctx` controls two independently owned cooperative contexts. See
  [EL0 isolation](el0-testing.md) and [contexts](el0-contexts.md).
- `usermem test` runs fixed context-aware buffer-copy checks. Both slots
  must be EMPTY; existing results and workloads are never reset implicitly.
  Test-owned slots are reset on completion or failure, with idle TTBR0
  restored. Overwritten payload stacks are never resumed. See
  [the user-memory contract and coverage](user-memory.md).
- `syscall test` runs finite real-EL0 calls through the production ABI and
  foreground dispatcher, independently and interleaved across both slots.
  Both slots must be EMPTY. It checks register/status preservation, request
  ownership, invalid operations/arguments and contained faults, then resets
  only its test-owned slots. See [system calls](syscalls.md).
- `ipc test` checks bounded copied transport, echo, private admission/error
  fixtures and claim rejection. It requires both contexts EMPTY and leaves
  its owned slots reset with no service claim. A minimal real EL0 trap sets
  up each request; assertions run in EL1, without client reply observation.
  See [IPC contracts and coverage](ipc.md).
- `ipc integration` runs complete EL0 request generation, IPC and resumed
  client-side verification, independently/interleaved/asymmetrically across
  both slots. Both must be EMPTY. It checks whole-peer isolation, owned
  fault containment/reuse and a calibrated client verifier, then resets its
  owned contexts. See [client integration](ipc-integration.md).

The [build guide](testing.md) describes boot and application inspection.
The command set does not provide temporary low/high execution or stack
switches. SVC/mapping tests retain fixed trusted output; system observations
and their ordinary presentation run in EL0.

## Memory and address provenance

```text
page test | runtest
dma [owner | cache | edge | usb ...]
```

Ordinary `memory`, `fdt memory`, `physmem` and `page` observations run in the
EL0 console through the [memory service](memory-information.md). Firmware
values are cached startup observations. Public aggregates require no grant;
physical addresses and detailed records require explicit `memory-observe`
launch authority. Unavailable and restricted information is labelled rather
than replaced by zero-sized memory. Installed estimates, ARM allocation,
mapped RAM, inventories and live allocator counts retain distinct meanings.

EL1 no longer registers `memory`, `physmem`, `fdt` or `cache`, or
provides bare `page` statistics. EL0 `fdt`/`fdt dma` report metadata and raw/
decoded firmware DMA observations through endpoint 6, with raw addresses
restricted. `page test` and `page runtest` remain trusted allocator tests;
both restore their allocations. Cache geometry is public through EL0.

The `dma` commands inspect ownership/cache behaviour and support bounded
exact-address USB transfers with status and generation retirement.
Ordinary MIDI clients never receive DMA allocations.

```text
dma owner
dma cache
dma edge
dma usb test
dma usb out <generation> <hex-PA> <hex-byte>... (1..64 bytes)
dma usb in <generation> <hex-PA> <1..64>
dma usb status
dma usb retire <generation>
```

The first four are synthetic checks. Exact-address transfers require a
fresh eligible generation, no production endpoint owner and an available
page-aligned PA below 3 GiB. OUT payloads for the MIDI fixture must contain
valid complete event packets. The selected allocation is submitted
directly; status reports requested/actual PA, CPU VA, full-width bus/TRB
addresses, correlation, lengths, ownership and resources. IN additionally
checks the deterministic sentinel outside the actual received extent.

One session owns both bulk endpoints and retains its allocation after
completion; no rearming or endpoint restart is offered. IN has a
ten-second deadline. Timeout keeps ownership uncertain and its history
sticky, even after a late completion. It never authorises release.
`retire` arms asynchronous generation teardown. RECLAIMED reports the
selected buffer; also require completed lifecycle and equivalent-state
resource accounting before another session. A replacement generation may
supersede the old lifecycle record.

## PCIe and MSI

```text
pci dma test
pci msi mode on | off
pci msi test
pci msi repeat-test
```

The EL0 `pci` command shows bridge/link/endpoint/BAR state. `pci dma` reads
the programmed inbound aperture; `pci dma test` checks physical-to-bus
translation and bounds against the configured software state, without a DMA
transfer. EL0 `pci interrupts` inspects endpoint capabilities, `pci msi`
the receiver, `pci msi irq` its counters/notifications, and `pci msi mode`
the live USB MSI service and latency/rearm statistics. These views retain
different provenance: endpoint, receiver, delivered IRQ and foreground
consumption. Raw configuration/address observations require `memory-
observe`. MSI mode configuration runs in EL0 with `msi-control`; the fixed tests remain EL1
operations.

Normal service uses continuous MSI. Its mode can be explicitly disabled
for a controlled test; verified disarming permits polling. Unverified
disarming retains fault evidence and stops USB service. Both MSI tests
refuse to alter configuration while continuous mode is enabled or its
state is unavailable. Unsupported commands also cannot prepare hardware.

`pci msi test` prepares its receiver and GIC route, then tests software
pending delivery of IRQ 180 with the endpoint disabled. It does not prove
physical VL805 MSI delivery. `pci msi repeat-test` performs complete
receiver/route/message setup and two No Op-driven hardware delivery/rearm
cycles, then verifies disarming. It subsumes a single hardware delivery
probe and does not require manual preparation commands.

For console firmware, launch an EL0 session with `msi-control`, disable
MSI with `pci msi mode off`, require verified disarming, exit and reset its
slot. Run the retained diagnostics at EL1:

```text
pci msi test
pci msi repeat-test
```

Relaunch an authorized EL0 console to enable MSI and inspect `pci msi irq`.
Diagnostic firmware retains EL1 `pci msi mode off/on` because it has no
interactive EL0 console for establishing these test preconditions.

Require the reported PASS and disarmed state before returning to normal
MSI service. Failed disarming requires investigation; do not treat a
failure as successful cleanup or automatically re-enable uncertain state.

## USB inspection and lifecycle

The observational commands below run in EL0. EL1 retains `auto on/off`,
live `auto ports`, live `hubports`, `enumerate`, mutating `recover` and
live `lifecycle port`, plus the fixed transport diagnostics. EL0 hubports
and auto ports show cached evidence with timestamps/epochs; they do not
issue GET_STATUS or replace a live refresh.


```text
usb
usb state
usb events
usb topology [detail]
usb devices
usb hubports [cached]
usb requests
usb request status|timing|ack <port> <ID>
usb hubirq
usb changes [status | dump]
usb resources
usb transfers <generation>
usb auto [on | off | status | ports]
usb enumerate port <1-4>
usb enumstate record <0-3>
usb recover [status] <generation>
usb lifecycle status <generation>
usb lifecycle port <generation>
```

The bare command inspects controller capabilities; `state` inspects live
register/DMA state. `topology` describes root protocol/port layout;
`devices` reports managed incarnations, generations and state. Qualified
`enumstate` retains failed-attempt evidence, including generation zero.
`hubports cached` in EL0 shows cached notification status. Bare `hubports`
adopts four independent deferred hardware refresh requests. Inspect their
retained outcomes with `usb requests`; the reads are not an atomic snapshot. `events`, `hubirq` and `changes` expose
controller dispatch, hub notifications and retained change history.
`resources`/`transfers` expose allocation and transfer ownership.

Automatic enumeration is the normal path. `auto` observes scheduler policy
and cached admission evidence; manual `enumerate` and `enumstate` retain
targeted
failure diagnosis. `recover` requests the existing gated recovery path,
not unconditional retry. Lifecycle `status` inspects retained executor
state, while `port` obtains physical connection/status/ownership evidence.
The latter performs deferred USB control I/O, separately from passive
status. Submission reports acceptance and an ID, not hardware success.
`usb request status|timing|ack PORT ID` inspects or acknowledges evidence.
Recovery completion can mean lifecycle armed and still continuing; gate
closure is not DMA quiescence. Generation, slot and physical connection
are not aliases. See the [request contract](usb-hardware-requests.md).
Console firmware excludes these duplicate EL1 hardware frontends.
Diagnostic firmware retains them for exclusive transport-test setup pending
diagnostic isolation; direct transport/fault/MSI tests remain privileged.

## USB transport and synthetic tests

```text
usb test ep0match
usb test ep0late
usb test ep0recovery
usb test stopout
usb test faultpaths
usb test routefault
usb test disablefault
usb test noops
usb test midiout <generation> [cable N]
usb test midiwrap <generation> [cable N]
usb test midiasync start <generation> [cable N]
usb test midiasync [status | reap] <generation>
usb test midiin [stream | read | status] <generation>
usb test midiin stress [start <generation> | status | reset]
```

The EP0/stop/routing/disable/fault-path tests are target synthetic checks;
PASS does not establish physical transfer. `noops` exercises 600 actual
command completions/ring progress. Direct MIDI OUT, asynchronous result
reaping, OUT-ring wrap and IN-ring stress remain transport-level probes;
a logical MIDI verifier does not establish those ring/ownership checks.
Physical sends require an external receiver to verify delivery.

These direct tests respect existing generation and queue ownership.
They may be refused while normal MIDI services own the endpoint. Run
only as isolated diagnostics using the established ownership lifecycle;
do not discard an active claim, drain another consumer or release
uncertain DMA to make a test start. Status remains available where the
underlying interface permits passive inspection.

## MIDI service and application boundary

`rx status`, `input status` and `output status/losses` below run in EL0
with memory-observe authority and expose counts, not queued MIDI payload.
The remaining controls, input selftest and logical-port operations run in
EL1. `usb test midiin status G` also runs in EL0; stream/read/stress remain
exclusive EL1 development operations.


```text
midi auto [on | off | status]
midi rx status <generation>
midi input [status <generation> | selftest]
midi output [status <generation> | losses]
midi port list
midi port bind <id> in|out <generation> <cable>
midi port [status | clear | open | close | read | change] <id>
midi port write <id> <status-hex> [data-hex ...]
midi port sysex ...
midi port verify ...
midi port generate start <id> <count> <rate>
midi port generate [status | stop | reset]
```

The native read/write/SysEx spellings above are development-only in the
diagnostic selection. Console firmware uses the [EL0 I/O](midi-io.md)
commands. Native open/close/I/O setup remains only in the diagnostic
selection; verifier and generator policy are application-owned.

`rx` inspects transport FIFO/staging, `input` the parsed per-cable queues,
`output` batching/completion/loss accounting, and `port` the logical
capability visible to an application. They answer different ownership
and loss questions. `write` accepts one short message locally; it is not
external delivery confirmation. The API and console use `write` for short
messages and SysEx payloads.

Bare `midi auto`, `usb auto` and `el0ctx` are status defaults. Explicit
status spellings also support interactive inspection.
Manual and automatic receive verification remain distinct: a bounded
manual drain versus continuous foreground consumption. See the
[MIDI diagnostic guide](midi-testing.md) for verifier syntax and outcomes,
and the [MIDI API](midi-api.md) for claims, backpressure and loss recovery.

## Authorized policy commands

Launch explicit instance-bound control grants independently:

```text
terminal console 0 usb-policy midi-policy msi-control
```

Add `memory-observe` only when restricted observation detail is needed.
Neither it nor `irq-control` grants MSI configuration permission. Public
`midi auto` and `midi auto status` report aggregate admission progress;
`midi auto detail` restricts last-generation information. `midi auto on/off`
changes future automatic attachment without releasing existing owners or
preventing explicit logical opens. Existing USB on/off behaviour is
unchanged. Policy acceptance does not establish attachment/enumeration.

`pci msi mode on/off` reports the authoritative transition outcome and
owner-operation microseconds, separately from configured/effective flags.
Repeated enable rejects; already-disabled success performs no new hardware
verification. Failed disarming remains uncertain and cannot be reported
as safe polling. Output failure does not roll back accepted policy.

Console firmware retires these EL1 mutation branches. Diagnostic firmware
retains them temporarily because it has no EL0 console for establishing
exclusive-test preconditions. Live USB queries and existing physical MSI,
transport/DMA/fault and logical MIDI diagnostics remain available. See
[policy contracts](subsystem-policy.md) for exact results and persistence.

Public MIDI resources are separate from diagnostic-selection-only native
open/close/session arrays. Normal console firmware excludes those inputs;
verifier/generator commands use public resources in EL0.
See [the complete ownership and wire contract](midi-resources.md). Public
close by logical ID rejects multiple retained incarnations; select an exact
resource ID. Definition creation can succeed without a usable binding.
Acquisition and output presentation are separate: use owner discovery after
a missing reply or failed printing, rather than opening speculatively.
