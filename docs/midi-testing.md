# MIDI diagnostic commands

The supported CME USB-MIDI path provides EL0 receive verification and
paced generation through public MIDI/time clients. Trusted EL1 transport
and DMA diagnostics retain their ownership and execution prerequisites.
Local acceptance, USB completion and independent reception remain distinct.

Launch `terminal console 0 midi-provision memory-observe` on console
firmware for application policy tests. Start requires the observation grant
for whole-definition/device readiness; routine owner I/O needs no admin.
See [application work](midi-work.md) for the exact checkpoint and readiness
contracts and the physical command sequence below. Diagnostic firmware
retains native port/session setup only for existing direct I/O procedures;
it has no privileged verifier/generator fallback.

## Paced production output generator

Use an already bound/opened logical OUT port with drained service output:

```text
midi port generate start 2 6000 100
midi port generate status
midi port generate stop
midi port generate reset
```

The count and rate are configurable (rate 1..1000 messages/s). The default
sequence is channel 15, CC 103, cycling values 0..127: `BE 67 VV`.
The generator pins the exact public resource and generation. Each explicit
application work cycle attempts at most one due write, alongside at most
32 automatic verifier event reads. Queue backpressure retains the same
message; no delays, busy waiting or catch-up submissions are introduced.

COMPLETE means all messages were accepted by the application API, not
USB confirmation or external delivery. Stop freezes CANCELLED (or FAILED
if permission was revoked); reset clears diagnostic state. Neither
discards accepted service output or closes the handle. Save status before
reset. Output-service counters report confirmation and loss independently
of the generator. An external receiver is needed to observe physical delivery.

The original public resource pins definition serial, generation and native
permission. A stale or disconnected resource terminates generation; it
never attaches to a replacement. Start requires drained output and no
active SysEx. The first submission follows one pacing interval.
COMPLETE/CANCELLED/FAILED statistics freeze; achieved rate measures API
acceptances over elapsed time, including backpressure. Preserve the result
before reset. The output service reports USB confirmation separately; only
reception by an independent physical peer establishes end-to-end delivery.

## Build

Run `make` from the repository root to produce `kernel8.img`, using the
AArch64 GNU toolchain. The default prefix is `aarch64-linux-gnu-`; override
`CROSS` if needed. See the [build guide](testing.md). A successful
build establishes compilation and linkage, not hardware operation.

## Automatic application receive verifier

The verifier in [`midi_work.c`](../userspace/applications/console/midi_work.c)
consumes only its exact public IN resource through `orgos_midi_read()`.
Application editor/presentation checkpoints call `console_midi_work()`;
automatic mode attempts at most 32 reads per cycle without printing,
waiting or recursively dispatching commands. Ordinary IPC traps are not
independently counted as application cycles.

Implemented console commands:

```text
midi port verify start <id> <count>       # manual mode
midi port verify start <id> <count> auto  # continuous bounded receive
midi port verify drain [1..64]           # manual only; default 64
midi port verify status
midi port verify stop
midi port verify reset
```

The port must already be a bound, opened IN definition. Start also requires
empty input queues/pending ABORTs, retired events and receiver FIFO/staging;
several of these checks cover the whole device/definition, not only the chosen
cable.

Every observed event advances the expected pattern: **channel 16, CC 102,
values 0 through 127 cycling**, beginning at zero. The verifier records total
observed, mismatches and the first mismatch's one-based position, expected
value and actual event. Realtime/SysEx/unexpected messages are events too, and
do not get silently filtered out. Extras can match the cyclic pattern with
zero mismatches and still fail by count.

`EMPTY` is idle. Disconnection, stale permission and other terminal
read/service statuses freeze distinct terminal outcomes; `DATA_LOST` is a
terminal read failure. Handle inspection can detect a loss before the accepted
prefix is consumed; this verifier is not a general drain-after-loss utility.

Automatic mode keeps looking for extras after the expected count. Status can
report FAIL while still consuming; reaching the count alone is not PASS. Stop
checks the original handle, stops consumption and freezes the result. **The
sender must have finished and the receive path must have drained before
stop.** Stop itself does not drain remaining events. PASS requires exact
count, zero mismatches and a valid original handle at the stop decision.
Missing events yield INCOMPLETE; excess/mismatching events yield FAIL. Later
input/handle invalidation does not change the frozen result. No receiver can
prove that a sender will not emit future messages after this boundary.

Manual mode reports exact-count PASS on status without requiring stop,
so it does not prove absence of later extras. Manual drain is
rejected during running automatic verification. Reset terminates either mode
and clears verifier state without closing the application's port or draining
its queues. Stop likewise does not close the port.

## USB transport diagnostics

The existing `usb test` commands inspect controller/transfer behaviour
and include synthetic fault paths and direct MIDI transfers. Their syntax
is in the [console reference](console.md#usb-transport-and-synthetic-tests).
A synthetic result does not establish physical transfer or external delivery.
Direct transfer diagnostics may be refused while ordinary MIDI services own
the endpoint; they must not displace an active claim or release uncertain DMA.

The receive verifier and output generator run in bounded EL0 application
cycles while ordinary kernel USB/MIDI servicing continues between calls.
Changing USB enumeration policy does not close existing generation or
logical-port ownership.
The generation, logical port ID and cable must come from the current system,
not from an earlier device incarnation.

## Public event, short-message and SysEx acceptance

Run `python3 tools/midi_resources_test.py`,
`python3 tools/midi_io_test.py` and
`python3 tools/application_capacity_test.py` on the host. The I/O procedure
uses production registry, input, output, port I/O, resource/session tables,
handlers, client and console parser. USB completions and context edges are
modeled. It exercises 0..7 and 239/240-byte payloads, exact partial suffix
retry, native queue pressure, loss ordering, original-generation retirement,
peer denial, 64/32 history limits, native claim exhaustion, blocked cleanup,
independent cleanup and continuing subsystem output after local claim
release. Production staged transport checks rejected reply extents and a
post-validation copy-out invariant without reinserting consumed input.
The lifetime procedure additionally runs production EXIT, fault, watchdog,
trusted termination and both reuse barriers with real native SysEx claims;
assembly/MMU/USB completion edges remain modeled. These are fixed host
procedures, not an application test-execution interface.

Build and image-check both `APP=console` and `APP=diagnostic`; publish the
console image last. On a physical Pi 4B use the console image, an adapter
with known IN/OUT cable counts and an independent MIDI sender/receiver.
Do not send arbitrary SysEx to an instrument whose commands are unknown.
Use a capture-only receiver or the existing controlled loopback setup.

1. At EL1 run the established `ipc test`, context/lifetime/watchdog,
   user-memory and mapping diagnostics. All must pass. Start
   `terminal console 0 midi-provision memory-observe`.
   Use `midi port list` and `midi port status 1` to identify existing
   definitions. If absent, bind an unused logical IN/OUT pair with
   `midi port bind 1 in G 0` and `midi port bind 2 out G 0`, replacing G
   with the actual current generation. Never silently redefine a live ID.
2. Run `midi port open 1`, `midi port open 2`, then
   `midi port resources`. Record exact public resource IDs and generation.
   Run `midi port read 1` with no incoming traffic: expect EMPTY. Send
   `90 3c 64` externally and read again: expect SHORT, length 3, original
   generation/cable and bytes 90/3c/64. Read once more: expect EMPTY.
3. Run `midi port write 2 90 3c 64`, then `... c0 05` and `... f8`.
   Replies establish local acceptance only. Independently capture the exact
   three-, two- and one-byte messages. Invalid length/data/status commands
   must not produce packets. Record printed native durations separately
   from receiver timestamps and USB output observations.
4. Run `midi port sysex begin 2`; record S from the reply. Run
   `midi port sysex write session S 01 02 03 04`, then
   `midi port sysex status session S` and
   `midi port sysex end session S`. Expect accepted prefix 4/4, ENDED,
   no claim and END termination mode 1. External capture must show exactly
   F0 01 02 03 04 F7. Test lengths 0, 1, 2, 3, 5 and 7 as well. Run
   `midi port sysex release session S` after inspecting each terminal row.
5. Begin another session; try an invalid tail such as `01 02 80`.
   Expect no accepted prefix. While active, a competing OUT cable on the
   same device must be BUSY, without affecting an independent device. Cancel
   the exact session, repeat cancel and inspect: no duplicate EOX. Missing
   or ambiguous logical selections require `resource R` or `session S`.
6. Begin, submit `01 02`, then exit without ending. The queued F0/01/02
   fragment must precede exactly one cleanup EOX when normal service permits.
   At EL1 inspect `el0ctx status 0` and `midi cleanup 0`, then reset and
   launch a fresh instance. Former IDs must not confer owner access.
   Use the fixed host lifetime procedure for deterministic full-queue
   pressure and contained-fault/watchdog cases; an ordinary terminal cannot
   promise to fill a queue before foreground service drains it.
7. With incoming events pending, disconnect/reconnect. Retain old R,
   reopen the definition and read by explicit `resource R`. Old retained
   events must show retired/original generation; the replacement resource
   cannot read them. Closing old R must leave replacement input intact.
   Generate sustained cable-local traffic to exercise accepted prefix,
   ABORT then DATA_LOST. Close/reopen that cable; another cable must remain
   usable. Record finite retirement loss rather than expecting unlimited
   history.
8. Repeat existing USB auto/lifecycle, polling/MSI, MIDI attachment,
   transport-loss and retained verifier/generator procedures. Console
   firmware's native port/open/close/verify/generate frontends must be absent.
   Verifier and generator commands run in EL0. Diagnostic firmware retains
   direct I/O setup for development procedures, with no native policy fallback.

Record event-read, short-write, payload and `midi cleanup` native durations,
EL0 command/IPC round-trip time if independently instrumented, and observed
MIDI service continuity under traffic/backpressure. Existing USB request
timing reports are separate USB-operation observations. Record external
capture and USB completion independently: neither follows from local
acceptance. Host clocks in these fixtures are synthetic and provide no
operational timing evidence. Hard real-time guarantees are not established.

## EL0 verifier and generator physical acceptance

### Foreground latency diagnosis

The fixed EL1 procedure `terminal timing start | status | stop` measures
foreground stages without changing their execution policy. Start clears
counters; stop freezes them before printing. Timing is off at boot. The
inactive path does not read the timer. Counters survive console exit and
context reset. No public IPC operation controls this development facility.

For a slow paced generator, start timing at EL1 before launching the
console. Open the bound OUT resource, run `midi port generate start 2 6000
100`, leave input idle for about 30 seconds, then print generator status,
stop generation and exit. At EL1 run `terminal timing stop` and retain all
rows. An input sender is unnecessary for this latency measurement. Do not
leave a failed receive test sending while measuring output alone.

The USB/MIDI, reclamation, control, console-session, EL1-poll and idle-delay
rows measure separate foreground stages. Resume/trap and IPC-dispatch are
nested within the console session. Full-MMU-audit includes every full
topology check, including root transitions omitted by `kmap audit` timing.
Nested rows overlap and must not be added together. Resume includes the
application computation until its next trap; dispatch excludes claim and
completion checks. Count, total, maximum and integer mean use microseconds.
Measurements include interrupts and nested instrumentation overhead.
Command presentation and time spent at EL1 also contribute; this procedure
does not establish external delivery or instrument individual USB drivers.

### Functional acceptance

Build and image-check both selections. Boot the console image on the Pi 4B
with the supported adapter. Connect an independent sender to adapter IN and
an independent capture receiver to adapter OUT. Disable unsolicited clock,
active sensing and other peer traffic for exact-pattern tests; unexpected
events are correctly treated as mismatches. Do not loop BE output back into
the BF verifier unless intentionally testing mismatches. Use a peer capable
of controlled finite counts/rates and logging exact raw bytes and timestamps.
No bundled external-sender implementation or extra firmware is required.

At EL1, with contexts EMPTY, run `kmap test`, `usermem test`, `syscall test`,
`ipc test`, `ipc integration` and `watchdog test 0`; require PASS. Then:

```text
el0ctx reset 0
terminal console 0 midi-provision memory-observe
usb devices
midi port list
```

The following sequence assumes logical IN=1, OUT=2, cable 0 and one known
current generation G. Substitute actual IDs/cables. If definitions are
absent, enter `midi port bind 1 in G 0` and `midi port bind 2 out G 0`,
replacing G with its numeric value. Do not overwrite existing definitions.
Keep the sender silent until ARMED. Open and record exact resource IDs:

```text
midi port open 1
midi port open 2
midi port resources
midi port verify start 1 256
```

If logical selection is ambiguous, substitute `resource R` for the numeric
ID, for example `midi port verify start resource R 256`. R is the exact
owned resource ID printed above, not the logical port or generation.
Start must reject backlog, retired evidence, pending ABORT or FIFO/staging
without consuming it. Finish/recover that ownership explicitly; never
flush a queue merely to make this test start.

Manual input test: send exactly 64 BF 66 VV messages at 20 messages/s,
VV=0..63, and stop that batch. Run `midi port verify drain` (default 64).
Send three further finite 64-message batches with VV=64..127, 0..63,
64..127, running the same drain command after each complete batch. Then:

```text
midi port verify status
midi port verify stop
midi port verify status
midi port verify reset
```

Require observed 256, zero mismatches and PASS, stable after stop. Do not
send 256 events without draining the finite 64-event queue in manual mode.
Repeat with `drain 1` and a short finite batch to check the explicit limit.
Send 0 then 7 against expected 0 then 1: require first mismatch position 2,
expected 1, actual BF 66 07 and the original public provenance. Inject one
realtime/SysEx event: it must be counted and reported, never filtered.
For a three-event run send only 0/1, drain and stop: require INCOMPLETE.

For automatic mode:

```text
midi port verify start 1 600 auto
midi port verify status
```

Send exactly 600 BF 66 VV messages at 100 messages/s, VV=n modulo 128.
Wait for the independent sender to finish. Repeated explicit status may
show RUNNING with observed 600 and zero mismatches; it must not claim PASS.
Use `midi input status G` and `midi rx status G` to check parsed queue,
pending ABORT, FIFO and staging drain, then stop:

```text
midi port verify stop
midi port verify status
midi port verify reset
```

Require PASS. Repeat expected 64 with 65 cyclic events: require FAIL by
count even if mismatches are zero. Stop must not silently consume extras.
While armed, `midi port read 1` must be rejected locally, while reads of an
independent input resource remain usable.

Start the external OUT capture before each generator run. Enter:

```text
midi port generate start 2 8 1
midi port generate status
```

Wait for COMPLETE (at least eight seconds), then save status/capture. Require
exactly eight BE 67 VV messages with VV=0..7. Check `midi output status G`
until native queued/in-flight work is drained before another start. Repeat:

```text
midi port generate start 2 256 100
midi port generate status
midi port generate start 2 1000 1000
midi port generate status
```

For each start, first wait for prior COMPLETE and native drain. Requested
rate is an upper local-acceptance target; lower achieved throughput is
possible. Require exact independent count/sequence, no message before the
initial interval, no catch-up burst after delay and separately recorded USB
completion/loss evidence. Queue-full retries must preserve the cyclic value.
Use the deterministic host fixture if ordinary physical service drains too
quickly to produce repeatable backpressure.

For sustained bidirectional operation, arm the external receiver, then:

```text
midi port verify start 1 6000 auto
midi port generate start 2 6000 100
midi port verify status
midi port generate status
memory
fdt memory
usb topology detail
usb history
midi port verify status
midi port generate status
```

After ARMED, the independent sender emits exactly 6000 BF 66 VV at 100
messages/s. Repeat interactive and large observation commands during both
runs. Require usable editing, continuing background counts and no
unexpected watchdog termination. Source and fixed host fixtures establish
the 32-read/one-write bounds; status metrics report target cycle timing.
After the sender finishes and input paths drain, stop verification and
require PASS; wait for generator COMPLETE and native drain, and compare
capture with exactly 6000 BE events. Record shared cycle max gap/duration
and timing-valid flag. These include IPC/kernel elapsed time and
measurement overhead, not just EL0 CPU time.

Also test `generate stop`, `generate reset`, `verify stop`, `verify reset`
while active. Resource associations and accepted subsystem output must
remain; input must not be flushed. Closing an active resource should freeze
its run as STALE RESOURCE before the next deadline, even at rate 1. Physical
disconnect should freeze DISCONNECTED; reconnect must not retarget or resume
a frozen run. Fresh explicit opens require new readiness checks. Save the
results before restarting. Do not use another instance's resource IDs.

Finally exit, let trusted resource cleanup complete, reset context 0 and
launch a fresh terminal instance:

```text
exit
el0ctx reset 0
terminal console 0 midi-provision memory-observe
midi port verify status
midi port generate status
```

Require no armed verifier and IDLE generator. Native MIDI permission/SysEx
reclamation remains the existing lifetime owner's responsibility. Repeat
ordinary USB auto/lifecycle, polling/MSI, UART, watchdog and public service
regressions. Diagnostic firmware retains direct native setup only; neither
profile has a native verifier/generator fallback.

Record requested rate, definite local count, achieved rate/elapsed time,
backpressure, USB completion/losses, independent received count/sequence,
verifier result and observed response/service gaps separately. Physical
capture and elapsed measurements cannot be inferred from host fixtures or
local acceptance. No hard real-time guarantee is established.
