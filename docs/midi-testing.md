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
