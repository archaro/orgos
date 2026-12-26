# MIDI console operation

The protected console uses public MIDI/time clients for logical resources,
event I/O, SysEx, receive verification and paced output. Native services
and USB drivers execute at EL1. Default console boot grants include the
independent provisioning and observation authority needed here. Use a
controlled sender/capture receiver such as HORACE for raw patterns.
Disable unsolicited clock, active sensing and MIDI thru for exact counts.
Local acceptance, USB confirmation and external receipt are distinct.

## Devices, definitions and resources

```text
usb devices
midi port list
midi port status 1
midi port status 2
```

`usb devices` reports managed records, hub ports, generations and state.
Use the current ACTIVE record. G below is its numeric generation, not a
hub port or slot. IN=1, OUT=2 and cable 0 are example logical assignments.
If absent, create definitions on unused IDs:

```text
midi port bind 1 in G 0
midi port bind 2 out G 0
```

For matching definitions, acquire permissions and record the returned IDs:

```text
midi port open 1
midi port open 2
midi port resources
```

BOUND describes a definition's association, not an application open.
`midi port resource R` inspects an owned resource;
`midi port close resource R` releases that exact incarnation. Definitions
can survive console replacement; application resources do not.

## Events, short messages and SysEx

```text
midi port read 1
midi port write 2 90 3c 64
midi port write 2 80 3c 00
midi port sysex begin 2
midi port sysex write session S 01 02 03 04
midi port sysex status session S
midi port sysex end session S
midi port sysex release session S
```

S is the session returned by BEGIN. Use capture-only equipment for arbitrary
SysEx: an instrument may interpret manufacturer payloads. Retry only an
unaccepted payload suffix after foreground progress.
`midi port sysex cancel session S` terminates the original claim; repeated
cancellation adds no duplicate EOX. Inspect terminal state before releasing
its history. See [I/O and cleanup](midi-io.md) for exact acceptance,
cancellation, retirement and pending-owner semantics.

## Receive verification

The expected pattern is channel 16, CC 102: `BF 66 VV`, VV cycling 0..127
from zero. Every event counts, including unexpected realtime/SysEx events.
A mismatch is distinct from input loss or service failure.

```text
midi port verify start 1 256
midi port verify drain 64
midi port verify status
midi port verify stop
midi port verify reset
```

Start with empty queues and keep the sender quiet until ARMED. For a
256-event manual run, send four finite 64-event batches, draining each
before sending the next. Values are 0..63, 64..127, 0..63, 64..127.
Restarting every batch at zero produces mismatches: drain preserves the
expected position. The undrained cable queue holds 64 events.

Automatic mode consumes up to 32 events per application work cycle:

```text
midi port verify start 1 256 auto
midi port verify status
midi rx status G
midi input status G
midi port verify stop
```

Send one continuous pattern after ARMED. Wait for the sender to finish and
queues to drain before STOP. Automatic status remains RUNNING at the
expected count; STOP freezes PASS for exact count, zero mismatches and a
valid original handle. Missing events are INCOMPLETE; extras fail by count.
Manual exact-count status cannot prove absence of future extras. Reset
clears policy without flushing queues or closing a resource. Sticky cable
loss requires explicit close/reopen.

## Paced output and service accounting

The generator sends channel 15, CC 103: `BE 67 VV`, cycling 0..127. It pins
the selected resource and attempts at most one due write per work cycle,
starting after the first interval. Rates are 1..1000 messages/s; achieved
rate may be lower. Backpressure retains the next message without catch-up.

```text
midi port generate start 2 256 100
midi port generate status
midi output status G
midi output losses
```

The finite generator reaches COMPLETE after 256 local acceptances. Its
next value is accepted count modulo 128: 0 for 256, 104 for 1000. The
native output service stays RUNNING for future work. Its counters are
cumulative for G, including earlier short/SysEx packets. Queue depth 0,
in flight 0 and accepted=confirmed indicate drained confirmed work;
independent capture establishes external delivery.

`midi port generate stop` freezes CANCELLED; reset clears policy. Neither
retracts accepted output or closes the resource. Closing/disconnecting the
pinned resource freezes failure; reconnect does not retarget it. IN
verification and OUT generation can run alongside lengthy observations.

## Foreground timing and diagnostics

```sh
make CATALOG=console BOOT=console FIRMWARE=development DIAG=foreground-profile
```

Profiling starts on first APPLICATION terminal ownership and freezes after
`DIAG_DURATION`, 30000 ms by default. Use `restart` after the window to
print frozen rows during safe KERNEL ownership. Nested MMU/resume/dispatch
rows overlap; do not sum them. Record actual traffic, setup overlap, rates,
queue/loss counts and external capture for comparisons. Bare `irq` reports
watchdog counters/budget; `irq status` reports only the ARM/CLEAR request.

Direct transport, wrap, raw IN, stress and exact-address DMA use
[fixed development procedures](development-diagnostics.md) with exclusive
original-generation ownership and native retirement. The
[build guide](testing.md) lists current host checks; modeled transfers do
not establish physical delivery, cache ordering or latency.
