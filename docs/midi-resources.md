# Application MIDI resources

An exact owned IN resource can be selected by `orgos_wait()` without consuming
input or holding a syscall claim. Its boot-unique resource ID pins the immutable
native definition serial, generation, cable and open token. The trusted predicate
checks original-open retired events, then the original cable FIFO/pending ABORT,
then loss/closure/disconnect. It constructs no device-wide diagnostic snapshot.
Another cable/open cannot satisfy the wait. Existing
`orgos_midi_resource_readiness()` retains its different whole-definition/device
empty-queue meaning for verification startup; its `ready` flag is not input readiness.

`orgos/midi.h` exposes protected logical definitions, owned resources and
SysEx sessions. Typed clients stage bounded copied IPC through endpoint 7.
The caller's exact live APPLICATION claim supplies identity; no application
request can choose another process credential or supply a native token.

Provisioning requires the independent `midi-provision` grant. Definitions
bind a logical ID/direction/cable to a selected device generation/key.
They can survive process replacement. Ordinary resource access requires
ownership, not provisioning or terminal authority. Whole-device observations
have their separate disclosure grant.

Native limits are 32 definitions, 64 resource records and 64 session
records, with up to 32 resources/sessions per process instance. Their
exhaustion is independent of process capacity. Original definition serial,
generation, open token and SysEx claim remain pinned. Stale IDs never
retarget a replacement definition or device.

```text
usb devices
midi port list
midi port bind 1 in G 0
midi port bind 2 out G 0
midi port open 1
midi port open 2
midi port resources
midi port resource R
midi port close resource R
```

G is an observed ACTIVE USB generation, not slot/port number. Use unused
logical IDs or reuse matching definitions. R is the returned exact owned
resource ID. Logical-ID convenience operations require an unambiguous owned
resource; `resource R` addresses one incarnation explicitly.

Closing releases only that exact permission, including its own unread or
retired input. It does not close another open. Application death revokes
new use immediately and advances native close/cancel in the foreground.
PENDING/BLOCKED obligations prevent process destruction. Cleanup does not
infer DMA completion, flush unrelated data or reopen on behalf of a new
instance. Replacements reacquire resources explicitly.

Information distinguishes original association, current binding, validity,
retired depth, overflow/drop counts, pending transitions and cleanup state.
Definition-wide retained counters are not the same as one open's events.
Resource readiness observes empty native queues/staging and valid original
ownership without consuming or preparing anything; sender silence is still
required before arming a verifier.

Exact API/encodings are in [public MIDI](../userspace/include/orgos/midi.h),
[MIDI ABI](../src/midi_abi.h) and [resource owner](../src/midi_resources.c).
See [I/O](midi-io.md) for consuming/writing data and sessions.
