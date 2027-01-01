# Console MIDI verification and generation

The console performs bounded application-local MIDI work between input and
presentation steps. Automatic verification drains up to 32 events per work
cycle. Generation attempts at most one due write per cycle; it never spins
on backpressure or accumulates catch-up credits.

After flushing presentation, the console waits on terminal input plus the exact
automatic verifier IN resource and/or the running generator's next deadline.
Otherwise it waits indefinitely for terminal input. A full verifier batch with
more input returns immediately from the level-sensitive wait; manual verification
adds no MIDI wait and consumes nothing automatically. Definite output queue-full
rejection retains the same value and retries no sooner than 1000 us later.
Indeterminate writes still freeze without replay. One failed activity leaves the
console and the other activity operational.

## Receive verifier

```text
midi port verify start 1 256 auto
midi port verify status
midi port verify stop
midi port verify reset
```

The expected pattern is channel 16 CC 102, `BF 66 VV`, with VV cycling
0..127 from zero. COUNT is 1..4294967295. Keep the sender silent until ARMED
and begin with empty original-resource queues. Every consumed event counts,
including realtime and SysEx; mixed traffic is not silently filtered.

Automatic mode continues checking for extras after the expected count.
Stop after the sender has finished and native input queues drained: exact
count, valid original resource and zero mismatches freeze PASS. Missing
input is INCOMPLETE; extra/mismatched data fails. Stop the verifier before
manual SysEx work. Reset clears its policy, not queues or resource ownership.

Without `auto`, `midi port verify drain 64` manually consumes up to 64 events.
The cable queue holds 64, so drain finite batches before adding another.
The expected value continues across batches rather than restarting at zero.

## Paced output

```text
midi port generate start 2 256 100
midi port generate status
midi output status G
midi port generate stop
midi port generate reset
```

Generation sends channel 15 CC 103, `BE 67 VV`, cycling 0..127. Rates are
1..1000 messages/s and the first write is due after one interval. Achieved
rate can be lower. Backpressure retains the same next value. COMPLETE means
COUNT local acceptances; native output can still be queued/in flight.
Stop freezes CANCELLED without retracting accepted work; reset clears only
application policy. Inspect drained native output and external capture
separately.

Both activities pin the original exact resource/serial/generation. Closing,
revocation, loss or reconnect freezes the appropriate failure; nothing
follows a replacement or recreates state after console EXIT. Foreground
presentation checkpoints allow these activities during ordinary commands.
Manual drain and work cycles remain bounded.
Reads drain accepted original-open events and any terminal ABORT before reporting
sticky loss/disconnect, preserving the native input ordering. Failure/status
observations retain the original resource identity.

## Foreground profile

`DIAG=foreground-profile` in a development console build collects timing
from first APPLICATION terminal ownership for `DIAG_DURATION` milliseconds,
30000 by default. After expiry, `restart` allows frozen rows to print under
kernel terminal ownership. Rows report calls, total, integer mean and maximum
microseconds. Nested resume/MMU/dispatch rows overlap and must not be added.
Zero calls is no measurement of cost.
