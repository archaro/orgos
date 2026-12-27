# Deferred USB hardware requests

Development procedures are selected at build time; the
[fixed catalogue](development-diagnostics.md) defines their execution and
ownership contracts.

Endpoint 4 separates bounded request adoption from USB hardware execution.
There are four static retained records, one for each managed downstream
port of the supported internal USB 2.0 hub. Each port admits at most one
QUEUED or RUNNING request. No controller resource is reserved by adoption;
normal subsystem admission remains authoritative. This is a USB-specific
facility, without an asynchronous IPC transport, scheduler or dynamic queue.

Request storage uses native operation, state, outcome and result types.
Enumeration stages and control results remain native observations until
`ipc_usb_codec.h` encodes a reply. The same codec supplies enumeration
and recovery conversions to the other USB observations.

## Owners and execution boundary

| Operation | Owner | Request completion |
| --- | --- | --- |
| Enumeration | `usb_enumerate_port` | Attempt returned/recorded |
| Recovery | Recovery/lifecycle | Gate closed and lifecycle armed |
| Hub refresh | `usb_hub_port_status` | Fresh GET_STATUS returned |
| Lifecycle refresh | Generation-qualified port getter | Fresh GET_STATUS |

Recovery uses `usb_enumeration_recovery_inspect_generation`,
`usb_enumeration_recovery_begin_generation` and
`usb_lifecycle_arm_generation`. Lifecycle refresh uses
`usb_lifecycle_port_inspect_generation`.

Enumeration may synchronously check hub status, debounce/reset, wait for
controller commands and control transfers, and allocate managed records,
slots and persistent endpoint resources. Failed attempts retain their
stage, detail and ownership evidence. `ALREADY_ATTEMPTED` reports the
recorded result without attempting enumeration again. Existing supported
speed, topology, capacity and transfer/lifecycle admission gates apply.

Recovery inspection rejects uncertain EP0 ownership, unconfirmed slot or
address, attempted bulk configuration and other existing ineligible states.
Begin closes the software submission gate and marks the device
DISCONNECTING. That is **not evidence that DMA has stopped**. Lifecycle
arming establishes a continuing foreground executor. Its subsequent
quiescence, Disable Slot, cleanup and rearm operations retain their existing
failure and quarantine rules. Closing the gate and failing to arm remains
an explicit partial result. Neither request completion nor acknowledgement
frees hardware-owned resources. Refresh performs synchronous control I/O;
observation does not acknowledge change flags or reconcile transfers.

USB foreground housekeeping performs root/hub change handling, bulk
completion/rearm, DMA diagnostics, MIDI output, stress/RX/input servicing,
binding reconciliation, lifecycle auto-arm, then one lifecycle operation.
Only then does request dispatch have an opportunity. Alternate opportunities
are reserved for automatic enumeration. On an explicit opportunity, at most
one of four records is selected round robin; if none can run, automatic
enumeration may proceed. MIDI automatic attachment and final binding
reconciliation follow. Both mechanisms use the same enumeration owner and
recorded-attempt/admission rules. An automatic attempt changing the target
record before explicit execution makes that request STALE; an already
recorded exact target can return the recorded attempt. There is no second
hardware ownership path. Existing automatic topology restrictions persist.

Execution requires foreground quiescence, a valid idle kernel MMU root,
no application service claim, a live exact requester with hardware authority,
and unchanged root/hub, downstream epoch, record index/incarnation and
generation. Existing owners recheck operation-specific admission and
uncertainty restrictions. IRQs never execute these requests. A request
turn alternates even when a particular request has become stale or denied;
other ports and automatic work retain bounded selection opportunities.
Synchronous operation duration remains unbounded by this selection budget.

A latched controller/root or hub-notification fault makes normal USB work
unavailable. New requests are rejected; queued requests fail UNAVAILABLE at
the next quiescent maintenance pass. Terminal records and RUNNING ownership
remain retained. A hub fault preserves the controller's existing event-drain
path, without authorizing transfer reuse, DMA reclamation or recovery.

## Identity, authority and lifetime

Request IDs are nonzero, monotonically allocated u64 values, unique for the
boot. Exhaustion rejects adoption without mutation. Port storage is never
an identity. Targets contain port 1..4, the retained u32 connection/request
epoch, record index 0..3, nonzero u64 record incarnation, and u32 generation.
Index 4 with zero incarnation/generation means no managed record. A failed
attempt can have an incarnation and generation zero. Recovery and lifecycle
refresh require a nonzero generation. A saturated epoch rejects adoption;
there is no wraparound reuse. The retained epoch is available even after an
automatic pending bit clears. Policy reconsideration can advance it too:
STALE can conservatively require rediscovery without a physical reconnect.
These software observations cannot prove that an unobserved physical change
has not occurred. Refresh also rejects a newly observed connection-change
bit; enumeration retains the existing owner's live checks.

Trusted automatic console policy explicitly grants hardware administration
to the newly admitted instance before terminal entry. The native mechanism
supports any configured process slot through trusted admission. The grant
is independent of terminal ownership, image identity, USB policy, MIDI
policy, MSI, IRQ, audit and memory observation permissions. Grant admission
uses trusted READY/YIELDED APPLICATION identity and existing memory checks.
There is one live association, following the other administrative domains.
No application can grant itself authority or supply a requester credential.

Hardware authority permits cached target queries, submission, inspection
of that exact instance's records, and acknowledgement of its own terminal
records. `memory-observe` permits target discovery and administrative
inspection of any retained requester, including a dead instance; it cannot
submit or acknowledge. Merely receiving a new hardware grant does not make
a replacement the old requester. Existing passive observation restrictions
remain: hardware authority does not grant raw register/resource inventories
or the separate passive recovery/lifecycle observations.

EXIT, contained fault, watchdog termination, trusted termination and reset
revoke the matching grant through `instance_resources`. Queued requests
become CANCELLED immediately, with identity and cancellation evidence
retained. Defensive foreground reconciliation does the same for a stale
association. Revocation of an old tuple cannot revoke a replacement grant.
A RUNNING operation stays USB-owned through completion, safe retirement or
quarantine. Records contain only copied trusted identities and values,
without application buffers, references or pinned backing. They add no
application reclamation barrier. The terminal receive epoch and any other
existing resource barriers still gate reuse. The single-core synchronous
owner cannot interleave normal application execution or death during its
hardware call; injected mid-owner death is a native ownership fixture only.

## States, outcomes and evidence

States are 1 QUEUED, 2 RUNNING, 3 COMPLETE, 4 FAILED, 5 STALE and 6 CANCELLED.
Adoption creates QUEUED. Revalidation either terminalizes it without entering
an owner or changes it to RUNNING, followed by a terminal result. RUNNING is
a retained execution state but normally cannot be queried concurrently by
EL0 in this serial model. No ordinary application cancellation is provided.

| Outcome code | Meaning |
| --- | --- |
| 0 | Pending; QUEUED/RUNNING only |
| 1 | Enumeration succeeded, or a fresh hardware observation completed |
| 2 | Recorded enumeration attempt; subsystem result may itself be failure |
| 3 | Enumeration owner returned not ready |
| 4 | Recovery classification ineligible; no begin/arm |
| 5 | Software gate closure failed; lifecycle not armed |
| 6 | Gate closed, lifecycle not armed; partial progress, no retry promise |
| 7 | Gate closed and lifecycle armed; recovery is still continuing |
| 8 | Refresh failed; no fresh observation published |
| 9 | Target changed; STALE, never silently retargeted |
| 10 | Requester authority lost before execution; CANCELLED |
| 11 | USB service unavailable |
| 12 | Enumeration failed; stage/detail and ownership evidence retained |

COMPLETE means the requested owner operation returned its defined success
or recorded-attempt result. It never promises external MIDI delivery or
completed lifecycle teardown. Inspect `usb lifecycle status G`,
`usb recover status G`, `usb enumstate record N`, resources and transfers
under their existing observation authority to assess continuing ownership.
Failed/unknown control completion may leave EP0, a slot, waiter, DMA buffer
or other resources owned or quarantined. No request path overrides those
existing prohibitions on reuse. Logical disconnection is not quiescence.

Progress bits are: 0 gate closed, 1 lifecycle armed, 2 new managed attempt
recorded, 3 fresh observation valid, 4 slot attempted, 5 slot confirmed,
6 prepare attempted, 7 address attempted, 8 bulk attempted, 9 EP0 operation
failed. Bits 16..19 encode enumeration stage 0..10 in the existing stable
stage order; all other bits are zero. Subsystem result uses the established
explicit USB enumeration codes; recovery classification uses the stable
0..12 observation codes. Hub results are the stable 0..10 hub codes.
For hub refresh, detail is `(control_result << 8) | completion_code`, with
control results 0..7 as in the observation contract. Unknown values map to
u32 maximum. Lifecycle-port refresh's existing bool owner loses detailed
transfer error information: result is zero on success, u32 maximum on
failure. This limitation is explicit, rather than fabricated success.

Fresh status/change/time and connection-owner code (0 unavailable, 1
unowned, 2 owned, 3 uncertain) are present only with progress bit 3.
Lifecycle refresh additionally retains prior notification sequence and
words; those are distinct from the new read. Failed or stale refreshes
publish zero fresh fields and no new freshness. Passive `usb hubports
cached` remains the old notification snapshot; refreshing neither relabels
it nor consumes it. Four hub-port reads are independent, never atomic.

## Retention and reconciliation

Status/discovery are non-consuming. A terminal record remains until a
subsequent **accepted** request on that port replaces it. ACK marks it
acknowledged but keeps its full evidence until replacement. Repeated ACK
returns AGAIN; QUEUED/RUNNING returns BUSY without change. ACK affects no
hardware event, lifecycle state, transfer ownership or DMA safety.

Each port carries cumulative replacement and unacknowledged-displacement
counts across record occupants. Rejected, malformed, unauthorized and
short-capacity calls do not allocate IDs, displace evidence or touch
hardware. Old exact IDs return LOST, never the replacement payload. A
not-yet-allocated ID returns FUTURE. Since IDs are global, an allocated ID
queried on the wrong port also returns LOST; it does not identify an owner.
Discovery returns the current authorized record or ABSENT. These absence
results have zero payloads; restricted current records return EACCES.

If submission's reply is lost or printing fails, use `usb requests` or the
per-port discovery client. Reconcile requester, operation and complete
target tuple before deciding what happened. Do not speculate by resubmitting
a potentially non-idempotent operation. There is only one retained occupant
per port; a later accepted request can displace this evidence. A replacement
instance needs explicit administrative observation authority to inspect it.

## Wire contract and clients

`src/usb_abi.h` defines endpoint 4 selectors. Operations 0..24 are unchanged,
including automatic policy 0/1. All selectors are full-width u64. Requests
and replies use explicit little-endian fixed-width fields, canonical
booleans and zero reserved bytes. No native struct, pointer or hardware
handle is serialized. The staged transport and controlled copies retain
the existing 256-byte limits and validation. Recognized request operations
check APPLICATION eligibility, authority, exact payload/reserved fields,
reply capacity and static arguments before mutation. Unknown selectors
return ENOSYS. Denied calls return EACCES; malformed calls EINVAL; small
capacity ENOBUFS, all without reply bytes. Transport-copy failure after
adoption does not roll it back.

Every reply starts with u32 observation result and u32 reserved zero;
remaining fields are u64 slots. PRESENT=0, UNAVAILABLE=1, ABSENT=4,
FUTURE=5 and LOST=6. Non-PRESENT payloads are all zero. Discovery permits
PRESENT/UNAVAILABLE/ABSENT; exact inspection/timing/ACK permit
PRESENT/UNAVAILABLE/FUTURE/LOST; target/submission permit
PRESENT/UNAVAILABLE. Visibility denial is transport EACCES, not wire STALE.

| Selector | Request bytes | Reply bytes | Payload after header |
| --- | --- | --- | --- |
| 25 TARGET | 8: u32 port, u32 zero | 56 | Target fields below |
| 26 ENUMERATE | 32: target tuple below | 40 | admission, ID, port, reason |
| 27 RECOVER | Same | 40 | Same |
| 28 HUB_REFRESH | Same | 40 | Same |
| 29 LIFECYCLE_REFRESH | Same | 40 | Same |
| 30 INSPECT | 16: u32 port, u32 zero, u64 ID | 256 | 31 fields below |
| 31 DISCOVER | 8: u32 port, u32 zero | 256 | Same |
| 32 ACKNOWLEDGE | Same as INSPECT | 32 | ACK outcome, ID, port |
| 33 TIMING | Same as INSPECT | 80 | Nine timing fields below |

TARGET reply slots are port, epoch, index, incarnation, generation and
available. Submission offsets are u32 port at 0, epoch at 4, generation at
8, index at
12, u64 incarnation at 16 and reserved u64 zero at 24. Operation types in
status are 1 enumeration, 2 recovery, 3 hub refresh, 4 lifecycle refresh.
Admission codes: 0 ACCEPTED, 1 BUSY, 2 TARGET_STALE, 3 REJECTED, 4 EXHAUSTED.
Only ACCEPTED has a nonzero ID and zero reason. Reasons are 0 success,
1 unauthorized (private defensive adoption result; IPC denies earlier),
2 unavailable, 3 epoch exhausted, 4 ID exhausted, 5 invalid static arguments
(private defensive result; IPC validates earlier), 6 busy, 7 target mismatch.
ACK outcomes: 0 NEW, 1 AGAIN, 2 BUSY. Port/index/epoch/generation slots must
fit their defined u32 domains; other restricted scalars follow the existing
observation enums. Boolean slots must be exactly 0 or 1.

The 31 status fields, in slot order starting at byte 8, are:

```text
ID, port, operation, state, outcome, requester_context, requester_instance,
expected_epoch, expected_index, expected_incarnation, expected_generation,
queued_us, started_us, finished_us, replacements,
unacknowledged_displacements, acknowledged, owner_entered,
subsystem_result, detail, progress, observed_index, observed_incarnation,
observed_generation, observation_us, status, change, notification_sequence,
notification_status, notification_change, connection_owner
```

The notification sequence is the full-width retained-history identity, or
zero when the cached notification has no publishable history identity.

Unobserved record index is 4; incarnation/generation are zero. Enumeration
may legitimately produce a different observed record/generation after
execution. Timestamps are boot timer microseconds; zero alone is not a
validity flag. State/owner-entered/freshness bits qualify them. Native record
padding is never copied. `orgos/usb.h` and `runtime/usb_observation.c` expose
named target, submit, inspect, discover, ACK and timing clients, independent
of terminal presentation. They validate exact lengths, reserved headers,
canonical fields, identities and impossible padding/freshness combinations.

## Persistent native transport operations

The controller owns one persistent command operation. Each device owns one
persistent EP0 operation, including copied completion data. The native
`xhci_command_start/poll/reap` and `xhci_control_start/poll/reap` interfaces
separate submission, bounded completion/deadline work and acknowledgement.
Submission returns immediately after publishing the operation; OK means
submitted, not completed. Setup, command and output pointers expire on
return. No caller stack pointer or callback survives submission.

Each operation has a nonzero boot-unique typed reference. Control references
also identify their original slot. Zero, stale, peer-slot and recycled-slot
references fail without advancing another operation, and clear the output
snapshot. Exhausted identities reject new submission instead of wrapping.
An unacknowledged result blocks another operation on that same transport
owner. Independent EP0 records can retain separate operations.

Polling never drains the event ring or waits for hardware. The existing
single foreground dispatcher delivers events to exact registered waiters.
`xhci_service` performs bounded operation progress after its event batch,
including when no event was available. A poll may also advance its selected
operation and return a copied snapshot. A completion already delivered to
its waiter takes precedence over a deadline check; no hardware completion
timestamp is inferred from when the foreground observes it.

Timeout and event/controller errors retain unresolved waiters and DMA
ownership. Pending and uncertain operations cannot be reaped. A matching
late completion can release its original waiter, but preserves the failed
result: it neither retries the operation nor advances its producer. A late
EP0 completion does not copy uncertain DMA data. Existing verified
retirement gates still govern allocation release and device-record reuse.
Reaping acknowledges copied results only; it never frees DMA allocations.
A terminal control snapshot can become stale after its device is safely
recycled. Command-ring failure and endpoint failure remain sticky.

The current boot, enumeration and lifecycle callers use blocking adapters
over this same engine. Those adapters drive the existing dispatcher rather
than a separate completion implementation. Migrating the higher callers
requires their own retained stage state and admission coordination; the
transport foundation alone does not make ordinary USB service nonblocking.
Request coordinators must still retain the original connection epoch,
managed-record incarnation, generation, slot and exact requester where
applicable. A transport reference supplies none of that upper-layer
authority and is not an application credential.

## Timing and remaining synchronous execution

TIMING slots are ID, submission duration, admission-to-owner delay, owner
duration, completion-to-first-terminal-inspection delay, inspection-valid,
maximum ordinary MIDI service gap, service passes and gap-valid. Durations
are microseconds. Submission measures handler entry through adoption and
reply encoding, excluding final metric bookkeeping, transport controlled
copies and UART. Owner duration encloses the operation dispatcher, its
existing owner call and result/identity classification. It is not pure bus
time. A cancelled/stale pre-owner request has zero admission delay and owner
time; owner-entered distinguishes that case. First successful terminal
status/discovery/timing inspection captures the observation delay once;
later reads cannot improve it. ACK alone is not an inspection measurement.

The global maximum measures intervals between successive ordinary MIDI
output-service boundaries in USB housekeeping, including other USB work,
EL0 execution, idle delay and diagnostic/UART stalls. It is boot-retained,
not per-request attribution. It does not measure latency while USB service
is permanently unavailable, and no first-interval estimate is fabricated.
Use separate cold boots for comparable isolated measurements. Continuing
lifecycle duration and interactive latency require sampled lifecycle/time
observations and external terminal timing; their sampling/UART overhead
must be reported. MIDI overflow, backlog and loss counters remain in their
existing observation APIs. Native fixture clock values test accounting,
not Raspberry Pi performance.

Synchronous hub GET_STATUS, enumeration, reset/debounce, command/control
completion waits, lifecycle operations, automatic enumeration and diagnostic
UART output remain architectural debt relevant to the touchscreen/MIDI
application. Deferred submission removes the long-lived IPC claim; it does
not make EL1 nonblocking. The EL0 execution watchdog does not bound these
EL1 calls. Measured maxima are observations, not real-time guarantees.

Reset polling uses a 500 ms elapsed-time budget, including GET_STATUS
latency, rather than a count of polling iterations. Checked expiry prevents
another poll; a poll returning after expiry cannot begin acknowledgement.
A synchronous control request already in progress can overrun that budget;
subsequent acknowledgement, verification and the 50 ms recovery interval
are separate work. The budget is not a 500 ms bound on the complete reset
or enumeration call.

The foreground waits have these distinct owners:

| Owner | Current wait |
| --- | --- |
| xHCI command submission | Up to one second per command completion |
| EP0 control transfer | Up to one second per transfer completion |
| Hub debounce | 100 ms stable connection, 25 ms sampling delays, 2 s polling budget |
| Hub reset | 1 ms polling delays, 500 ms polling budget, 50 ms recovery |
| MIDI startup quirk | Synchronous Bulk OUT completion followed by 20 ms settling |
| Enumeration | Composes the hub, command, descriptor and quirk operations |

These waits occur in automatic enumeration as well as explicit requests.
Hub-change processing precedes ordinary MIDI service; lifecycle operations
can also wait for Stop Endpoint or Disable Slot commands. Limiting one
operation per foreground pass does not bound the time spent in that pass.

Removing the waits requires persistent command/control ownership and
bounded submission/completion steps before the hub and enumeration callers
can return between stages. Their current stack-local state and reply
buffers cannot survive a return. A retained operation must pin its original
connection epoch, managed-record incarnation, generation, slot and exact
requester where applicable. Timeout or revocation must stop new stages
without treating outstanding hardware work as safely cancelled. The event
ring retains a single foreground consumer. Waiting code must not call the
whole USB service or enter an application.

For physical command transport acceptance, build and check:

```sh
make -j4 CATALOG=console BOOT=none FIRMWARE=development DIAG=noops profile
make CATALOG=console BOOT=none FIRMWARE=development DIAG=noops userspace-check
```

Boot `obj/development/console-none/kernel8.img`. **No console commands
apply.** Require initialization success and `600 sequential commands:
PASS`; the command adapter exercises the persistent engine through ring
wrap. Native fixtures separately verify returning between pending polls
and failure/late-completion cases. This procedure does not establish a
bound on ordinary USB foreground latency.

For physical reset/enumeration acceptance, build:

```sh
make -j4 CATALOG=console BOOT=console FIRMWARE=production profile
make CATALOG=console BOOT=console FIRMWARE=production userspace-check
```

Boot `obj/production/console-console/kernel8.img` on the Pi 4B. With the
test device initially unplugged, enter:

```text
usb auto off
usb hubports cached
```

Connect a supported test device to an unused connection. Inspect
`usb hubports cached` and `usb auto ports` to identify its internal hub
port N, then enter these commands with N and the returned request ID I:

```text
usb enumerate port N
usb requests
usb request status N I
usb request timing N I
usb devices
usb request ack N I
usb auto on
```

Require successful enumeration and ACTIVE device state, or an attributable
failure retaining its original ownership. Save owner duration and maximum
MIDI service gap. Healthy hardware does not reproduce the slow-control
deadline cases; the native hub-reset fixture supplies those timed inputs.

## Console and diagnostic separation

With hardware authority, EL0 supports `usb enumerate port N`, `usb recover
G`, `usb hubports` and `usb lifecycle port G`. Submission prints an accepted
ID and returns to the prompt. Use `usb requests` and `usb request
status|timing|ack PORT ID`. There is no application polling loop or implicit
retry. The checked parser validates the whole command before action;
formatter/output errors propagate. A failed multi-port command may have
adopted earlier ports. Discovery reconciles them. Hardware authority alone
supports generation lookup through cached per-port targets.

Live hardware work runs through the USB foreground owner after the IPC
claim releases. `usb auto ports` is a cached admission observation. Fixed
DMA, completion, raw transport and MSI procedures use trusted build
selection with their declared ownership and retirement requirements.
Neither firmware environment contains an interactive recovery interpreter
or native command frontend.

See [build verification](testing.md) and the
[procedure catalogue](development-diagnostics.md) for execution boundaries.
