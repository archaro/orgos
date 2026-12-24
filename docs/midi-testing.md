# MIDI diagnostic commands

The supported CME USB-MIDI path provides EL0 receive verification and
paced generation through public MIDI/time clients. Trusted EL1 transport
and DMA diagnostics retain their ownership and execution prerequisites.
Local acceptance, USB completion and independent reception remain distinct.

Boot production console firmware for application policy tests; automatic
context-0 admission supplies independent provisioning/observation grants.
Start uses the observation
grant for whole-definition/device readiness; ordinary owner I/O needs no
admin grant. See [application work](midi-work.md) for checkpoint contracts.
Native transport development uses [fixed procedures](development-diagnostics.md).
There is no privileged port setup, verifier or generator fallback.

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

Use trusted build selection in the [development catalogue](development-diagnostics.md)
for direct MIDI output, transfer-ring wrap, asynchronous OUT, exclusive raw
IN, IN stress, backpressure and exact-address DMA procedures. The old
`usb test` and `midi input selftest` UART forms are retired. Physical target
identity and exclusive ownership are checked by native mechanisms; no test
takes over a production receiver or releases uncertain DMA.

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

1. Run named `ipc`, context/watchdog, `user-copy` and `mapping` development
   procedures in separate trusted builds/boots; retain their actual
   outcomes. Boot production console firmware for application operation.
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

Build `make APP=console FIRMWARE=development DIAG=foreground-profile`.
The console starts automatically. Open a bound OUT resource and run the
paced generator. Profiling starts on first application terminal ownership and
freezes after 30 seconds (or trusted `DIAG_DURATION` milliseconds). Use
`restart` to print retained rows during safe KERNEL ownership. The old
`terminal timing` commands are removed.
Nested MMU/resume/dispatch rows overlap; do not sum them. The catalogue
states measurement boundaries and limitations. This is an observation
procedure alongside normal automatic application supervision.

### Functional acceptance

Build and image-check both selections. Boot the console image on the Pi 4B
with the supported adapter. Connect an independent sender to adapter IN and
an independent capture receiver to adapter OUT. Disable unsolicited clock,
active sensing and other peer traffic for exact-pattern tests; unexpected
events are correctly treated as mismatches. Do not loop BE output back into
the BF verifier unless intentionally testing mismatches. Use a peer capable
of controlled finite counts/rates and logging exact raw bytes and timestamps.
No bundled external-sender implementation or extra firmware is required.

Run the fixed development `mapping`, `user-copy`, `syscall`, `ipc`,
`ipc-integration` and `watchdog` procedures in separate boots; retain their
actual outcomes. Then boot production console firmware for application
acceptance:

```text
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

Finally exit and let trusted reclamation and automatic supervision admit
a fresh instance before querying its application state:

```text
exit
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
