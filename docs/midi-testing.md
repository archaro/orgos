# MIDI diagnostics and physical validation

The supported CME USB-MIDI path has on-device receive verification,
transport diagnostics and synthetic self-tests. Physical validation
requires a Raspberry Pi, a supported adapter and an external MIDI peer;
a synthetic PASS does not establish controller DMA, cables or delivery.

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

## Physical CME test procedure

Use the supported CME USB-MIDI interface path (the source specifically contains
CME U2MIDI Pro descriptor/initialisation handling), an external MIDI sender and
appropriate MIDI cabling. Inspect the actual device generation and
selected cable before opening a logical port. Other device descriptors
or endpoint layouts may not be supported.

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
   with their values at the start of the test. A clean normal run
   should not introduce loss, malformed/rejected packets or hardware failure;
   record pauses and peaks, not just the verifier verdict. Idle-discard counts
   can legitimately reflect traffic sent before subscription.

Output tests require observing the external receiver as well as local queue/
completion statistics. `midi output status G` and `midi output losses` distinguish
local acceptance, USB confirmation and abandoned packets; none proves external
MIDI delivery. Physical unplug/replug, overflow recovery and extra/missing-message
runs should record their own expectations rather than being labelled normal PASS.

## Bidirectional traffic check

Use the Pi's U2MIDI Pro and an independent MIDI peer with DIN connections
in both directions. On HORACE, Ubuntu under WSL2 can use unprivileged
ALSA RawMIDI through `amidi`; ALSA sequencer support is not required.
Discover the actual port with `amidi -l`. The examples use `hw:0,0,0`.
Keep startup traffic separate and let it finish before measuring payloads.
Use fresh capture filenames and no MIDI echo or other producer/consumer.

With logical IN port 1 and OUT port 2 open on the current generation,
start an unfiltered capture in one HORACE terminal:

```sh
amidi -p hw:0,0,0 -a -c -r midi-out.bin
```

Prepare this sender in another Bash terminal, leaving it at the prompt:

```sh
(
  read -r -p 'Arm the Pi verifier, then press Enter: ' _ || exit 1
  for ((n = 0; n < 100; n++)); do
    printf -v message 'BF 66 %02X' "$n"
    amidi -p hw:0,0,0 -S "$message" || exit 1
    sleep 0.1
  done
)
```

On OrgOS, arm receive verification, require ARMED, then start generation:

```text
midi port verify start 1 100 auto
midi port generate start 2 100 10
```

Promptly press Enter in the sender terminal. The independent sequences
are IN `BF 66 VV` and OUT `BE 67 VV`, both beginning at zero. Inspect
both statuses while they run and confirm the console stays responsive.
The requested rates are pacing targets, not measured delivery rates.

After both producers finish, allow input and output queues to drain.
Require generator COMPLETE, 100 accepted messages and output-service
accepted/confirmed deltas of 100, with no new failures or losses. Stop
the verifier and require AUTO/STOPPED PASS, 100 observed, zero mismatches
and no malformed/rejected/lost input. Compare page/USB resource counts
in equivalent service states; a normally armed IN waiter is legitimate.

Stop HORACE's capture with Ctrl+C after the line is quiet. Generate the
expected complete-status serial stream and compare all bytes:

```sh
for ((n = 0; n < 100; n++)); do
  printf -v message '\\276\\147\\%03o' "$n"
  printf '%b' "$message"
done > midi-expected.bin
cmp midi-expected.bin midi-out.bin
```

This byte comparison expects explicit status bytes on every message. If
the peer uses legitimate running status, compare decoded complete CC
events while keeping the original stream; do not drop malformed,
unexpected, missing or extra events. Host submission, USB confirmation
and physical DIN delivery remain distinct outcomes.

## Terminal coexistence

Use current generations/cables and unused logical definitions. For the
integrated terminal test the examples reserve IN 1 and OUT 2; do not replace
another owner's definitions or drain its queues. With generation G:

```text
midi port bind 1 in G 0
midi port open 1
midi port bind 2 out G 0
midi port open 2
midi port status 1
midi port status 2
midi input status G
midi rx status G
midi output status G
midi output losses
midi port verify start 1 600 auto
```

Require quiet, empty queues, no active SysEx and ARMED automatic verification.
No earlier generator may be RUNNING. `terminal acceptance duplex` starts
the existing generator for 600 channel-15 CC-103 events at 100/s before
handover; `terminal acceptance midi` requests input coexistence only. The
host serial tool waits 15 seconds by default after binary verification while
the application polls for its final `done` acknowledgement.

Start the external output capture before duplex, using the existing
`amidi -p hw:0,0,0 -a -c -r terminal-midi-out.bin` procedure with the actual
host device. In another host terminal, send exactly 600 channel-16 CC-102
messages, values i & 127, at 10 ms targets after the serial tool announces
binary verification. One Linux RawMIDI sender, using the actual character
device corresponding to the external peer, is:

```sh
python3 - /dev/snd/midiC0D0 <<'PY'
import os, sys, time
fd = os.open(sys.argv[1], os.O_WRONLY)
try:
    due = time.monotonic()
    for i in range(600):
        if os.write(fd, bytes((0xbf, 0x66, i & 127))) != 3:
            raise RuntimeError("short MIDI write")
        due += 0.010
        time.sleep(max(0, due - time.monotonic()))
finally:
    os.close(fd)
PY
```

Use one producer/consumer per direction with no echo. This is host pacing,
not a hard delivery-time guarantee. The target independently requires
multiple receive-progress samples spanning at least five seconds while
actual terminal ACK polling continues (at least 100 steps). Duplex also
requires at least 500 output acceptances after application ACK polling begins,
then COMPLETE/600. Report the actual initial/final counts and time samples;
a final PASS alone is not overlap evidence.

After the producer finishes and the serial utility reports PASS/recovery:

```text
midi port verify stop
midi port verify status
midi port generate status
midi input status G
midi rx status G
midi port status 1
midi port status 2
midi output status G
midi output losses
usb resources
```

Require frozen verifier PASS, exactly 600 observed, zero mismatches/terminal
failure, drained queues and no attributable new overflow, malformed,
rejected or lost traffic. Record pauses/peaks independently. Duplex requires
600 generator acceptances, drained output, corresponding USB confirmation
deltas and no new losses. Stop the external capture after the line drains
and compare the complete expected stream:

```sh
python3 - <<'PY'
from pathlib import Path
expected = bytes(b for i in range(600) for b in (0xbe, 0x67, i & 127))
actual = Path('terminal-midi-out.bin').read_bytes()
assert actual == expected, (len(actual), len(expected))
print('External MIDI output: PASS, 600 messages')
PY
```

If a peer uses running status, preserve the original capture and compare
decoded complete events as in the bidirectional procedure; do not discard
unexpected events. UART binary capture, MIDI local acceptance, USB completion
and external MIDI reception are distinct evidence. Input-only coexistence
plus separate output verification is a valid narrower result when available
hardware cannot support simultaneous directions; it is not simultaneous
bidirectional acceptance. Save evidence before `midi port verify reset` or
generator reset. A failed duplex run stops further generation from the run
it started, retaining accepted counts, backpressure and queued output.
Inspect generator status and output drain/losses after terminal recovery;
an already COMPLETE or FAILED result is preserved. Refused setup does not
stop another generator or admit application contexts.

## Target-only synthetic diagnostics

Existing console commands include `midi input selftest`, `usb test stopout`,
`usb test faultpaths`, `usb test routefault`, and related EP0/disable diagnostics.
`usb test stopout` includes synthetic Bulk OUT completion validation for full
success, nonzero residual, wrong TRB, failed code and late uncertain completion.
These self-tests exercise synthetic states on the target and do not prove
physical USB transfers. Low-level MIDI stream/stress diagnostics have
explicit ownership and can conflict with an application receiver; use
them in separate, controlled runs.
