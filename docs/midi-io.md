# Public MIDI events, output and SysEx

Endpoint 7 extends [definitions and resources](midi-resources.md) with
owner-scoped I/O. Applications include `<orgos/midi.h>`; they never include
private native MIDI headers. The reusable client has no terminal, parsing,
USB packet construction, waiting or retry policy. Ordinary I/O needs no
administrative grant. Every operation checks the live trusted APPLICATION
claim and exact context/instance ownership. Provisioning, observation,
terminal ownership and image identity confer no peer-owner rights.

## Native effects and publication

READ removes one authoritative native event. EMPTY is normal idle input.
Original-generation retired evidence is read through the original stored
handle, before DISCONNECTED. Accepted prefix, terminal ABORT and sticky
DATA_LOST remain ordered; DATA_LOST never becomes EMPTY. Close/reopen is
cable-local recovery. Retired storage is finite and loss-accounted. A
replacement open cannot consume old evidence, nor can closing the old open
consume replacement input. Events have no native arrival timestamp.
`retrieved_us` is service retrieval time, not arrival or external timing.

WRITE preserves the native one-to-three-byte vocabulary and encoder:
channel voice, supported system common and realtime messages, with exact
lengths and seven-bit data. Unsupported/reserved statuses remain rejected.
Short messages accept one complete message or nothing. QUEUE_FULL means no
short-message acceptance; retry only after ordinary foreground progress.
A device-wide SysEx claim restricts writes on its other cables too.

The transport validates complete user extents, stages the request, checks
shape, authority and sufficient reply capacity before native action. The
irreversible boundary is native event removal, queue acceptance or claim
acquisition, before copying the staged reply back. Malformed, unauthorized
or short-capacity requests cannot cause these effects. A copy-out failure
after successful validation is an IPC invariant failure: production panics.
There is no soft copy-out retry or rollback. Application/terminal failure
following publication also does not reinsert input or retract output.
Retrieval does not promise exactly-once application processing.

Local acceptance, queued output, USB submission, USB completion and external
reception are distinct. Closing a permission or killing its owner does not
retract subsystem-owned output. Unknown replies/completions must not cause
speculative replay. For missing BEGIN replies use SESSION_NEXT/GET instead
of acquiring again. For missing payload replies inspect retained totals and
last acceptance before deciding whether the outcome can be reconciled.
There is no general exactly-once request or retransmission protocol.

## Session records and ownership

A private static table contains 64 records globally and at most 32 per
instance. Each row stores the owner tuple, public session/resource IDs,
original native definition serial, generation, cable, open token and claim,
state, accepted totals, last acceptance/result/duration, timestamps,
termination evidence and reclamation flag. No caller supplies native fields.
Resource and session IDs share one nonzero, non-wrapping u64 boot allocator.
They are distinct typed lookups: a wrong-domain ID is STALE. IDs are not
secret authority. Exhaustion fails before a native claim is acquired.

BEGIN validates record capacity and identity availability first, then calls
the authoritative native begin and publishes the trusted association before
returning. Publication is an infallible bounded store. Native claims remain
device-wide, so record capacity does not imply 64 simultaneous claims.
A failed begin leaves no new untracked claim. Native u32 claim exhaustion
also fails closed without wrapping.

PAYLOAD accepts 0..240 bytes per call (16-byte header plus payload fits the
256-byte request). The entire submitted buffer is validated as seven-bit
before acceptance. Native staging and queue capacity determine an exact
accepted prefix, even when the result is QUEUE_FULL. Retry only the known
unaccepted suffix after returning to ordinary servicing. Do not resend the
whole buffer. A total counter saturates with a flag; per-call accepted
counts remain exact. Native queued-fragment accounting saturates rather
than wrapping to zero and forgetting cancellation obligations.

States are ACTIVE=1, END_PENDING=2, CANCEL_PENDING=3, ENDED=4, CANCELLED=5,
BLOCKED=6. An END intent stops further payload; it can be retried after
service progress or changed to CANCEL. CANCEL_PENDING/BLOCKED allow cancel
retry, not payload or END. QUEUE_FULL/BUSY retain the original association
and native claim. Other native termination failures become BLOCKED.
Inspection success is separate from native validity and claim presence.
No inspection retargets a session after reconnect.

END queues staged bytes and EOX through the native contract. CANCEL drops
uncompleted staging, preserves already queued fragments and, while the
original output is running with queued fragments, appends EOX. With no
queued prefix it only releases staging. Offline/failed output releases the
local claim without proving framing completion, USB completion or DMA
quiescence. Repeated successful cancel is harmless; repeated end returns
NOT_OPEN. Stale sessions cannot terminate replacement claims.

Termination evidence codes are NONE=0, END=1, CANCEL_STAGING=2,
CANCEL_EOX=3, CANCEL_OFFLINE=4, CLAIM_ABSENT=5. `termination_status` retains
the native validity immediately before the successful local termination.
CANCEL_EOX means local terminator acceptance, not external reception.
Accepted totals include staged payload that cancellation can discard.

Terminal records remain inspectable and count against the explicit 64/32
record limits until SESSION_RELEASE or instance termination. RELEASE is
terminal-only, returns BUSY for unresolved sessions and STALE on repetition.
No implicit eviction discards unresolved ownership. Resolved history does
not pin reset or replacement, and revocation discards resolved history.
Applications must release history when finished with it to avoid their own
record exhaustion. Bounded ascending SESSION_NEXT lists only the caller's
retained records; zero starts, EMPTY ends.

## Termination and reclamation

Application-independent lifetime code immediately revokes new owner calls
on EXIT, contained fault, watchdog or trusted invalidation. It retains exact
session/resource associations for foreground cleanup. Revocation performs
no hardware operation. At a quiescent idle-root boundary each MIDI step
tries at most one round-robin native session cancellation and one resource
close. A resource with an unresolved linked session cannot close; other
resources can progress. Ordinary USB/MIDI service runs between attempts.
There is no cancellation wait loop, forced device teardown or timeout that
assumes uncertain hardware is safe.

Pending/blocked native claims retain both explicit-reset and direct-
replacement barriers. Rejection preserves backing, identity and termination
evidence. Terminal handover is an independent barrier. After local native
claim and permission release, queued EOX/output and in-flight or quarantined
DMA remain subsystem-owned and need not pin the application context.
Cancellation does not reclaim USB transfer buffers or prove quiescence.

Memory-observation authority can query aggregate CLEANUP for an exact
currently retained context/instance. It exposes counts, last native cleanup
phase/result/duration and saturated attempt count, not peer IDs or payload.
The EL0 `midi cleanup CONTEXT INSTANCE` command uses this restricted
observation. No privileged interactive cleanup command remains. A blocked
terminal can prevent interactive inspection; trusted retained supervisor
evidence and fixed procedures remain available. Observation never advances
cleanup. Phase 0 is none, 1 cancellation, 2 close.
A failed cancellation reason remains visible while unrelated close succeeds.

## Wire contract

Selectors are full-width u64. All integers are explicit little endian;
request lengths and successful reply lengths are exact. Transport errors
publish no reply: EACCES for authority, EINVAL for shape/reserved/identity
syntax, ENOBUFS for reply capacity, ENOSYS for unknown/high-bit operation.
Native/service failures use the unchanged service result values 0..17.
Selectors 0..17 and their reply-validity rules remain unchanged.

Every reply below starts with u32 service result at offset 0 and canonical
u32 association-valid at offset 4. Unlike selectors 8..17, valid can be 1
on a known-association native failure, including EMPTY/QUEUE_FULL. BEGIN
and RELEASE are valid only on success. A zero valid flag requires all
remaining reply bytes zero. All following fields occupy consecutive u64
slots starting at offset 8, including booleans and bounded numeric codes.

| Selector | Request | Reply bytes and payload |
| --- | --- | --- |
| 18 READ | u64 resource | 128; event fields below |
| 19 WRITE | 16-byte short request below | 32; resource, accepted bool, us |
| 20 SYSEX_BEGIN | u64 resource | 32; session, resource, us |
| 21 SYSEX_PAYLOAD | Header + bytes below | 48; payload slots below |
| 22 SYSEX_END | u64 session | 184; session fields below |
| 23 SYSEX_CANCEL | u64 session | 184; session fields below |
| 24 SESSION_GET | u64 session | 184; session fields below |
| 25 SESSION_NEXT | u64 after-session (0=start) | 184; session fields below |
| 26 SESSION_RELEASE | u64 terminal session | 32; session, zero, zero |
| 27 CLEANUP | u32 context, u32 zero, u64 instance | 80; cleanup fields below |

Resource/session request IDs are nonzero except NEXT's start marker.
CLEANUP context is 0..1, instance nonzero; obsolete tuples return STALE.
WRITE offsets: resource u64 at 0, length u8 at 8, status u8 at 9, data0 u8 at
10, data1 u8 at 11, reserved u32 zero at 12. Length is 1..3; unused data
fields must be zero. Native vocabulary errors return INVALID_ARGUMENT
without acceptance. PAYLOAD offsets: session u64 at 0, count u32 at 8,
reserved u32 zero at 12, exactly count bytes at 16; count is 0..240.

PAYLOAD reply slots are session, exact accepted count, state, native
validity and native duration us.

Event slots in order:

```text
resource, logical port, original serial, original generation, cable,
event_valid, type, status, length, data0, data1, byte, retired,
native duration us, retrieved us
```

Types are SHORT=1, BEGIN=2, DATA=3, END=4, ABORT=5, mapped explicitly from
native events. SHORT uses status/length/data0/data1, zero byte. DATA uses
byte (0..127), ABORT preserves its native reason byte. BEGIN/END have no
payload. Other inapplicable fields are zero. Non-event outcomes retain
association provenance and duration but zero event/payload/retired/time.

Session slots in order:

```text
session, resource, logical port, original serial, original generation,
cable, state, native validity, claim_present, accepted_total,
accepted_saturated, staged, fragments, last_result, last_accepted,
last native operation us, created us, finished us, reclaim, terminating,
termination mode, pre-termination native validity
```

`staged` is 0..2 while the original claim exists; fragments describe that
claim and retain its last observed count after release. No shared queue
depth or another cable's claim is disclosed. Timestamps are local monotonic
observations, not external delivery times. Cleanup slots in order:

```text
context, instance, resources, unresolved sessions, blocked records,
phase, last result, last native operation us, attempts
```

## Console and retained native consumers

```text
midi port read [ID | resource R]
midi port write [ID | resource R] hh [hh ...]
midi port sysex begin [ID | resource R]
midi port sysex write [ID | session S] [hh ...]
midi port sysex end|cancel|status|release [ID | session S]
midi port sysex sessions
midi cleanup CONTEXT INSTANCE
```

Brackets here denote alternative selection, not literal input. Logical-ID
selection requires exactly one own matching association, including retained
terminal sessions. It never silently picks a replacement. Use explicit IDs
when ambiguous. Complete parsing precedes mutations. The console's 255-byte
line limit is smaller than the SDK's maximum payload request. Presentation
failure does not undo acceptance/consumption. Numeric states/termination
modes in output use the codes above; every output acceptance remains local.

Console firmware excludes native port setup/I/O and its formatting helper
from kernel inputs. Diagnostic firmware temporarily retains native setup
for direct transport procedures. Verification and paced generation use
[public application work](midi-work.md); native policy/state/foreground
calls are removed. Direct transport/DMA procedures remain separate. No
general test-execution IPC or extra firmware selection is introduced.

RESOURCE_READINESS selector 28 is specified in
[application work](midi-work.md).
It is an owner-scoped, restricted non-consuming definition/device property,
not a privileged operational-policy operation. Existing selectors 0..27
retain the contracts above.

Native duration observations exclude outer IPC copies and terminal output;
read retrieval time is separate. Cleanup durations measure one native
attempt, not total reclamation latency. USB completion and external capture
require independent measurements. Foreground hardware/diagnostic/UART
latency remains debt; bounded MIDI IPC introduces no hardware wait. No hard
real-time guarantee follows. See [physical validation](midi-testing.md).
