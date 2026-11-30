# MIDI diagnostics and physical validation

The supported CME USB-MIDI path has on-device receive verification,
transport diagnostics and synthetic self-tests. Physical validation
requires a Raspberry Pi, a supported adapter and an external MIDI peer;
a synthetic PASS does not establish controller DMA, cables or delivery.

Testing of the MIDI interface has been completed, and sending and receiving
MIDI messages has been proven.  See the [kernel validation record]
(higher-half-testing.md) for test scope and gaps. That report does not provide
a separate count/result for every verifier or target-only fault-injection
command described below, and does not establish a fresh hardware run after
subsequent source cleanup.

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
reset. Require drained production output, matching confirmation/loss
counters and the complete independently captured sequence for physical
acceptance.

## Build

Run `make` from the repository root to produce `kernel8.img`, using the
AArch64 GNU toolchain. The default prefix is `aarch64-linux-gnu-`; override
`CROSS` if needed. See the [baseline build guide](testing.md). A successful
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

## Physical CME test procedure

Use the supported CME USB-MIDI interface path (the source specifically contains
CME U2MIDI Pro descriptor/initialisation handling), an external MIDI sender and
appropriate MIDI cabling. Record actual model(s), firmware, topology, cable
number, generation and kernel revision with results. The
[validation record](higher-half-testing.md) records the user-reported
acceptance run; the commands below describe how to repeat a detailed receive
check, not a transcript of a separately measured run. Exhaustive physical
multi-cable validation is not recorded.

For a 600-message receive check:

1. Boot `kernel8.img`, use the UART console to inspect the device generation, and
   provision/open a logical IN cable. For example, replacing `G` with the current
   generation and choosing an unused logical ID:

   ```text
   midi port bind 1 in G 0
   midi port open 1
   midi port status 1
   midi input status G
   midi rx status G
   ```

2. Ensure earlier input and pending/retired events are handled and queues are
   empty. Do not run an independent diagnostic receiver/read or another consumer
   on the tested stream. Arm before starting the external sender:

   ```text
   midi port verify start 1 600 auto
   ```

3. Send exactly 600 channel-16 CC-102 messages, values `i & 127` for `i = 0..599`,
   at 10 ms spacing. Do not issue manual drain commands. Wait for the sender to
   finish and allow foreground receive processing to reach the expected count
   with empty queues. Inspect status/queue snapshots, then stop and inspect:

   ```text
   midi port verify status
   midi input status G
   midi rx status G
   midi port verify stop
   midi port verify status
   midi port status 1
   ```

4. Expect frozen PASS, 600 observed, zero mismatches and no terminal failure.
   Inspect input per-cable fault/overflow/drop counters, malformed counts,
   pending ABORTs and queue depths; inspect receiver rejected counts, FIFO/staged
   depth and hardware queue/peak/pauses/failed state. Compare cumulative values
   with the baseline rather than assuming a fresh boot. A clean normal run
   should not introduce loss, malformed/rejected packets or hardware failure;
   record pauses and peaks, not just the verifier verdict. Idle-discard counts
   can legitimately reflect traffic sent before subscription.

Output tests require observing the external receiver as well as local queue/
completion statistics. `midi output status G` and `midi output losses` distinguish
local acceptance, USB confirmation and abandoned packets; none proves external
MIDI delivery. Physical unplug/replug, overflow recovery and extra/missing-message
runs should record their own expectations rather than being labelled normal PASS.

## Target-only synthetic diagnostics

Existing console commands include `midi input selftest`, `usb test stopout`,
`usb test faultpaths`, `usb test routefault`, and related EP0/disable diagnostics.
`usb test stopout` includes synthetic Bulk OUT completion validation for full
success, nonzero residual, wrong TRB, failed code and late uncertain completion.
These self-tests exercise synthetic states on the target and do not prove
physical USB transfers. Low-level MIDI stream/stress diagnostics have
explicit ownership and can conflict with an application receiver; use
them in separate, controlled runs.
