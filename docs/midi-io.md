# MIDI events, output and SysEx

Acquire separate owned IN and OUT resources as described in
[MIDI resources](midi-resources.md). Keep normal foreground USB/MIDI service
running between calls. Local queue acceptance, USB completion and external
MIDI receipt are different observations; only external capture establishes
what a peer received.

## Events and short messages

```text
midi port read 1
midi port write 2 90 3c 64
midi port write 2 80 3c 00
midi rx status G
midi input status G
midi output status G
midi output losses
```

Numbers in write payloads are hexadecimal. Input returns one event or EMPTY.
SHORT contains a complete message; SysEx is BEGIN, DATA bytes, then END or
ABORT. Events retain original generation/retirement provenance. Do not mix
old accepted input into a newly opened resource.

A short write is accepted whole or rejected. BUSY/QUEUE_FULL permits retry
only after foreground progress and only for definitively unaccepted work.
An IPC/reply failure after a side effect can be indeterminate; inspect
retained state rather than assuming rollback or replaying bytes.

Output counters are cumulative per native generation. Queue depth zero,
in-flight zero and accepted=confirmed indicate drained USB-confirmed work,
not external delivery. Message counts differ from USB packet/byte counts.
Sticky input DATA_LOST preserves accepted prefix/ABORT and requires explicit
close/reopen. Do not let another cable's loss alter a valid permission.

## Streaming SysEx

```text
midi port sysex begin 2
midi port sysex write session S 7d 01 02 03
midi port sysex status session S
midi port sysex end session S
midi port sysex release session S
```

S is the returned session ID. Use capture equipment for arbitrary payloads.
The payload operation reports an exact accepted prefix; retry only the
remaining suffix after progress. END stops further payload and can remain
pending until staging/EOX is accepted. Inspect definitive terminal state
before releasing retained session history.

`midi port sysex cancel session S` cancels the original claim. Cancellation
can discard staged bytes; when required it queues one EOX, preserving order
with already accepted output. Repeated cancellation does not duplicate
EOX. Cancellation or application death is not proof that a hardware transfer
is finished. Normal cleanup barriers retain uncertain resources.

Sessions pin resource, definition serial, generation, cable and native claim.
A replacement instance receives neither the old session nor its permission.
Use explicit session IDs when association might be ambiguous. The public
client and native status results are separate from transport/codec errors.
See [native API](midi-api.md) for lifetime/status semantics and
[console background work](midi-work.md) for paced traffic.
