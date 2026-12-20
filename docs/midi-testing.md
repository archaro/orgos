# MIDI diagnostic commands

The supported CME USB-MIDI path provides receive verification, a paced
output generator and transport diagnostics through the trusted EL1 console.
These commands retain their existing ownership and lifecycle requirements.
Local output acceptance, USB confirmation and physical MIDI delivery are
distinct observations.

Public definition/resource acceptance is described in
[the build/testing guide](testing.md#public-midi-resource-acceptance).
Native EL1 open/close, verifier, generator and session arrays remain for
these I/O diagnostics. In console firmware, provision definitions in an
explicitly authorized EL0 session, close its public resources and exit,
then acquire separate native diagnostic handles. A public resource ID is
not a native diagnostic handle. Diagnostic firmware retains its native
provisioning setup until fixed-procedure isolation.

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
The generator pins the existing handle and generation. Each foreground
iteration attempts at most one due write, alongside at most 32 receive
verifier events. Queue backpressure retains the same message; no delays,
busy waiting or accumulated catch-up submissions are introduced.

COMPLETE means all messages were accepted by the application API, not
USB confirmation or external delivery. Stop freezes CANCELLED (or FAILED
if permission was revoked); reset clears diagnostic state. Neither
discards accepted service output or closes the handle. Save status before
reset. Output-service counters report confirmation and loss independently
of the generator. An external receiver is needed to observe physical delivery.

The original handle pins definition, generation and open token. A stale
or disconnected handle terminates generation; it never attaches to a
replacement. Start requires drained output and no active SysEx. The
first submission follows one pacing interval. COMPLETE/CANCELLED/FAILED
statistics freeze; achieved rate measures API acceptances over elapsed
time, including backpressure. Preserve the result before reset. The
output service reports USB confirmation separately; only reception by
an independent physical peer establishes end-to-end delivery.

## Build

Run `make` from the repository root to produce `kernel8.img`, using the
AArch64 GNU toolchain. The default prefix is `aarch64-linux-gnu-`; override
`CROSS` if needed. See the [build guide](testing.md). A successful
build establishes compilation and linkage, not hardware operation.

## Automatic application receive verifier

The diagnostic verifier in
[`console_midi_port.c`](../src/console_midi_port.c) consumes
through the existing opened logical IN handle and `midi_port_read()`. It does
not read the USB transport directly or open a replacement generation. The main
loop calls `console_midi_service()` after USB service and before console
polling; automatic mode consumes at most 32 events per iteration without
printing, delaying, blocking or recursively servicing USB.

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

The receive verifier and output generator run in bounded foreground steps
alongside USB service and the EL0 console. Changing USB enumeration policy
does not close their existing device-generation or logical-port ownership.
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
   firmware's EL1 read/write/SysEx frontends must be absent; native verifier,
   generator and their open/close setup remain available. Diagnostic
   firmware retains direct I/O setup for development procedures.

Record event-read, short-write, payload and `midi cleanup` native durations,
EL0 command/IPC round-trip time if independently instrumented, and observed
MIDI service continuity under traffic/backpressure. Existing USB request
timing reports are separate USB-operation observations. Record external
capture and USB completion independently: neither follows from local
acceptance. Host clocks in these fixtures are synthetic and provide no
operational timing evidence. Hard real-time guarantees are not established.
