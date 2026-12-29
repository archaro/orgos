# Native MIDI API

EL1 callers include [src/midi.h](../src/midi.h); protected applications use
[orgos/midi.h](../userspace/include/orgos/midi.h) and copied IPC. USB, parser,
registry and transport headers are internal implementation boundaries.

Native calls are nonblocking and serialized in the ordinary foreground.
They do not pump USB services, retain caller buffers or execute concurrently
on IRQs/other cores. Return between attempts so queued work can progress.
Read/query outputs are caller-owned snapshots, not live mutable objects.

## Identity and results

A logical definition has ID 1..32, a device key, cable 0..15 and exactly one
direction. Device capabilities can advertise fewer cables. IN and OUT opens
are separate even for the same device/cable. MIDI channels are encoded in
message bytes and are independent of USB cable numbers.

A definition serial identifies one definition; USB generation identifies
one device incarnation; an open token identifies one permission. Handles
pin all three. Redefinition or reconnect never authorizes an old handle to
follow a new binding. Tokens are boot-scoped, nonrepeating and fail on
exhaustion. Discovery does not provision or silently choose an ambiguous
binding. Authorized provisioning is separate from native handle access.

Compare explicitly with `MIDI_STATUS_OK`, whose numeric value is zero.

| Status | Meaning |
| --- | --- |
| OK | Local success/acceptance, not external delivery |
| EMPTY | No event, notification or further discovery entry |
| NOT_OPEN | Inactive/closed permission or stopped service |
| DISCONNECTED | Changed definition/generation or revoked association |
| BUSY | Another open or SysEx claim prevents the operation |
| QUEUE_FULL | Backpressure; retry only unaccepted work after progress |
| FAILED | Service failure or unclassified lower-layer rejection |
| INVALID_ARGUMENT | Invalid pointer, ID, direction or MIDI payload |
| NOT_DEFINED | Numeric ID has no definition |
| AMBIGUOUS | More than one eligible matching device |
| DATA_LOST | Sticky cable input loss requiring explicit recovery |

Queries can succeed while `info.status` describes a stale/closed capability.
Check both the function result and supplied validity. Zero-initialize
handles/sessions; preserve active objects until explicit release. Copying
one aliases a capability rather than creating an independent open. Clearing
or overwriting a struct does not release its underlying permission.

## Operations

`midi_port_next`/`get_info` discover provisioned definitions. Open IN/OUT
with `midi_port_open`; use `midi_port_get_handle_info` for the original
permission. `midi_port_read` yields SHORT, SYSEX_BEGIN, SYSEX_DATA,
SYSEX_END or SYSEX_ABORT. F0/F7 become BEGIN/END; DATA holds one seven-bit
payload byte. SHORT contains a complete one-to-three-byte message.

`midi_port_write` accepts a complete short message or rejects it without a
partial message. Streaming SysEx uses begin, payload write and end/cancel.
Payload writes report an exact accepted byte prefix. Cancellation can
discard staged bytes and terminate an already-started stream with EOX;
accepted staging is not a promise of complete external delivery.
Realtime handling preserves its defined interleaving without breaking the
session's exclusive claim. Do not replay indeterminate accepted output.

Input queues/parsers are isolated per cable. Accepted prefix and terminal
ABORT remain available after loss, followed by DATA_LOST. Close/reopen the
application-owned cable to recover; a saturated cable must not stall peers.
Disconnect retains eligible original-generation events for the original
open, rather than leaking them to a replacement.

The public header is authoritative for exact types and signatures. See
[application resources](midi-resources.md), [I/O usage](midi-io.md) and
[foreground application work](midi-work.md).
