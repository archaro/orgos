# Public MIDI definitions and resources

Endpoint 7 exposes logical definitions and instance-owned port permissions.
The USB, parser, input and output services still run at EL1. Definitions and
binding observations are public to eligible APPLICATION callers. Resources
belong to exact trusted context/nonzero-instance pairs. A numeric logical
port, public binding key or resource ID does not independently confer access.
[MIDI I/O](midi-io.md) extends these permissions with event retrieval, short
output and instance-owned SysEx sessions.

## Native owners and execution

The registry in `midi_ports.c` holds 32 definitions. `midi_ports_usb.c`
reconciles their keys against the bounded managed-device snapshot and
provides generation-qualified definition creation. The same native port
owner holds open tokens, permission validation, transition queues and retired
input. `midi_input.c`, `usb_midi_rx.c` and `midi_output.c` retain their
service and transport ownership. Existing automatic MIDI attachment remains
independent of explicit opens and definition provisioning.

Public resources retain the exact native definition before acquiring a
handle and release that retention after safe close. Binding changes do
not release retention. Native removal rejects retained definitions without
consulting the public resource table.

The resource owner retains native status, session and termination types.
`ipc_midi_codec.h` converts them to public service values; wire layout and
reply validity belong to the endpoint handlers.

Native get/next/handle/lifecycle inspections can call `port_update`: binding
changes retire accepted input into storage tagged by original open token,
release the old cable permission and append a connection transition. This
is bounded software reconciliation, not a public event read or destructive
transition dequeue. Retirement loops are bounded by the existing finite
input FIFO and terminal ABORT. USB topology reconciliation remains ordinary
foreground work. There is no atomic multi-reply snapshot.

An explicit input open can start the ordinary shared receiver, prepare a
DMA buffer, register a waiter, publish one asynchronous receive TD and ring
the existing doorbell. It does not wait for its completion, reset a port,
configure endpoints or pump a nested service loop. The native xHCI checks
still reject exclusive diagnostic, lifecycle, ring and controller conflicts.
A failed startup can leave subsystem-owned preparation or uncertain hardware
resources; it creates no untracked application permission. Output open
initializes or reuses the existing service without transmitting a message.
Native close releases permission and selected input state, without waiting
for hardware or retracting accepted output. These inspected operations fit
the existing synchronous foreground IPC claim regime. Synchronous USB
hardware requests and their latency debt remain separate.

## Definitions, provisioning and history

A definition consists of logical ID 1..32, nonzero u32 definition serial,
IN/OUT direction and a public root/hub/VID/PID/cable key. Serial allocation
never repeats within a boot: allocating u32 maximum exhausts the counter,
and later creation fails. Native open tokens follow the same non-wrapping
rule. USB generations identify original enumerated incarnations separately.
A key can remain defined while UNBOUND or AMBIGUOUS. A successful definition
creation is not a promise of a usable binding. A bound definition has one
nonzero current generation. Input and output are separate definitions.
Identical keys in the same direction cannot alias the same endpoint.

MIDI provisioning is an independent trusted instance-bound grant, implemented
with the common instance-association mechanism. It authorizes key creation,
checked generation/cable creation, expected-serial removal and the explicit
shared transition dequeue. It grants no resource-owner permission or MIDI
attachment/USB/MSI/IRQ/audit/low-level observation authority. Those grants,
terminal ownership and image identity do not imply provisioning authority.
Ordinary applications can open existing definitions without any admin grant.

Creation compares with absence: expected serial zero requires an empty ID.
An occupied ID returns BUSY, or STALE for a mismatched nonzero expected
serial. There is no silent redefine or forced cross-owner close. Remove
requires a nonzero matching serial and rejects a current native open, any
trusted resource for that definition (including retired or pending cleanup),
or a retained native output SysEx claim at its socket/cable. Callers must
close their own resources before removal. Native `midi_port_undefine` also
checks trusted resources, so trusted native callers cannot discard another
application's permission or retired input. Its remaining private diagnostic
semantics are unchanged; the public removal path is deliberately stricter
than the old administrative close-and-remove operation.

GET/NEXT report current definition, binding and pending/dropped transition
counts without dequeuing history. `midi port change ID` uses this current
observation; repeated queries can miss intermediate transitions. The
separately authorized DEQUEUE consumes the oldest shared native transition,
affecting all existing consumers of that definition's eight-entry queue.
Overflow retains the newest transitions and counts displaced older ones.
There are no subscriber queues or complete-history guarantees. Existing
finite retirement loss counters and native event storage remain intact;
public definition discovery does not reveal queued MIDI data or owner IDs.

## Trusted resources and transactions

`midi_resources.c` owns 64 fixed trusted records and a maximum of 32 records
per exact instance. These limits count retained and pending associations,
not just currently usable opens. They do not enlarge the registry or promise
64 simultaneous native opens. A record contains trusted owner tuple, unique
u64 public ID, original key, original native handle/definition serial/
generation/open token, lifecycle state and acquisition timing. Native
handles, tokens, pointers and caller-supplied owner fields never cross IPC.

Public IDs are nonzero, monotonically allocated and never reused within the
boot. Identity exhaustion rejects acquisition. Reusing storage cannot revive
an old ID. Every owner operation independently checks the live APPLICATION,
owned service claim and exact context/instance association. Provisioning or
observation permission cannot inspect or release another instance's resource.
An existing peer ID returns transport EACCES without a payload; an absent or
released ID returns service STALE. Owner NEXT never reveals peer IDs.

OPEN first validates shape/capacity, instance/global record capacity,
identity availability, expected definition serial and current generation.
UNBOUND, AMBIGUOUS and stale targets are explicit rejections. Native open
then applies its existing one-current-open-per-definition and shared-service
rules. A free record and available public identity are established before
native acquisition. After native success, publication consists only of
infallible copied scalar/handle assignment in the same serial foreground
call. IDs advance only on successful native acquisition. No fallible
allocation or rollback step follows acquisition.

Reply-copy or application-output failure after this boundary does not undo
the open. Reconcile with owner RESOURCE_NEXT, matching logical ID, serial
and original generation. Do not speculate by opening again. Resource
traversal is bounded, live and ordered by increasing public ID.

Inspection returns service OK for an existing owned association even if its
native validity is DISCONNECTED, DATA_LOST or NOT_OPEN. Association lifecycle
ACTIVE means retained owner association, not necessarily usable hardware.
Original serial/generation/key never retarget on reconnect. Current binding
is reported separately. The original open's retired count and current
selected input cable's queue/loss counts are available. Retirement-drop and
missed-retirement totals are explicitly definition-wide across opens of the
same original serial, qualified by a separate accounting-valid flag. They
cannot attribute which open lost events. These logical-definition totals
are distinct from restricted device-wide transport observations. Shared
device-wide queues, output backlog and another cable's SysEx state remain
restricted under their existing observation APIs. Output or stale input has
no valid selected-cable queue snapshot and zero queue fields.

CLOSE names an exact public ID. Native failure/BUSY preserves the record;
success clears it only after safely releasing the permission and its own
retired events. Repeating close returns STALE. Closing an old-generation
resource cannot close a replacement resource. Accepted output belongs to
the output service and can continue after permission closes. Input close
only discards its own unread/retired events and parser state; other cables
continue. An original output claim at the resource's generation/cable blocks
close, even when the native handle has become stale. Explicit close does
not cancel an active claim; end or cancel the session first. Termination
is not evidence of DMA quiescence.

## Application lifetime and event I/O

`instance_resources` participates directly in termination, reset and direct
replacement admission. Revocation marks matching resources PENDING without
calling native owners, and revokes provisioning authority immediately.
Subsequent eligible owner operations fail the trusted lifetime check.

At a quiescent idle-root foreground boundary, reconciliation detects stale
instances and tries at most one native session cancellation and one native
permission release, round robin across retained
cleanup records. It checks the kernel root before native work; empty/live
resource tables do not trigger an extra mapping audit. BUSY/QUEUE_FULL stays
PENDING; other native release failures become BLOCKED and remain accounted
for. Later bounded passes can resolve either state after external progress.
No record is discarded to force cleanup success. Reconciliation is safe to
repeat and never accepts replacement instance credentials for old records.

Both authoritative reuse paths consult table status. A live resource also
prevents an otherwise permitted trusted reset from silently abandoning it.
Termination evidence, old instance and backing remain until cleanup and
terminal handover complete. Terminal handover alone does not permit reuse.
Once application permissions are safely released, independently owned output,
receiver or quarantine evidence does not unnecessarily pin that application.

The [event and SysEx contract](midi-io.md) extends the same trusted table
using stored original handles and exact native claims. Session cancellation
must resolve before affected output permissions close; pending or blocked
cancellation retains both reuse barriers. No DMA ownership is reclaimed on
application death. Independent permissions can still be released.

## Endpoint 7 wire protocol

Operations 0..7 retain their existing assignments and observation/policy
contracts. New operations use full-width u64 selectors, explicit
little-endian fixed-width fields and exact lengths, under the existing
256-byte staged controlled-copy transport. Requests never include an owner
credential, native token, pointer or active flag. Check order is APPLICATION
eligibility, recognized selector, admin permission where applicable, exact
length, reply capacity, static fields and semantic identities before native
mutation. Reserved fields must be zero. Unknown/high-bit selectors return
ENOSYS. Authorization failure is transport EACCES; malformed requests EINVAL;
short capacity ENOBUFS. Ordinary errors publish no reply bytes.

Every reply for selectors 8..17 starts with u32 service result at byte 0 and canonical u32
valid at byte 4. Valid is one exactly for result OK. All payload fields are
u64 slots beginning at byte 8; non-OK payloads are entirely zero. Successful
inspection's native validity is a separate payload field. No C structure or
private enum order is serialized.

| Selector | Request | Reply bytes |
| --- | --- | --- |
| 8 DEFINITION_NEXT | u32 after-ID, u32 zero | 128 |
| 9 DEFINITION_GET | u32 ID, u32 expected serial (0=current) | 128 |
| 10 DEFINE_KEY | Eight u32 fields below | 128 |
| 11 BIND_GENERATION | Six u32 fields below | 128 |
| 12 REMOVE_DEFINITION | u32 ID, u32 expected nonzero serial | 32 |
| 13 OPEN | u32 ID, serial, generation, reserved zero | 32 |
| 14 RESOURCE_NEXT | u64 after-resource-ID (0=start) | 232 |
| 15 RESOURCE_GET | u64 nonzero resource ID | 232 |
| 16 CLOSE | u64 nonzero resource ID | 32 |
| 17 CHANGE_DEQUEUE | u32 ID, u32 expected nonzero serial | 48 |

DEFINE_KEY fields are ID, expected serial, root, hub, vendor, product, cable,
direction. Root/hub are 1..255, VID/PID 0..65535, cable 0..15. BIND_GENERATION
fields are ID, expected serial, nonzero generation, cable, direction and
reserved zero. The existing USB owner validates actual cable availability,
active generation, slot/connection agreement and usable MIDI enumeration.
An unknown requested generation returns STALE; a retained non-active device
returns DISCONNECTED. Other native provisioning rejections remain FAILED.
Direction codes are IN=0, OUT=1. Binding codes are UNBOUND=0, BOUND=1,
AMBIGUOUS=2, mapped explicitly from native values.

Definition reply slots, in order:

```text
ID, definition serial, direction, root, hub, vendor, product, cable,
binding state, generation, bound boolean, pending changes, changes dropped,
change capacity (8), operation duration us
```

REMOVE reply slots are logical ID, removed serial, duration us. OPEN/CLOSE
slots are public resource ID, logical ID, native operation duration us.
Resource replies contain these 28 slots:

```text
resource ID, logical port, original serial, original generation,
direction, cable, original root, hub, vendor, product, association state,
native validity result, current serial, current generation, current binding,
original retired depth, selected queue valid, queue depth, queue capacity,
queue peak, data lost boolean, overflow packets, dropped packets,
native open duration us, inspection duration us, retirement accounting valid,
definition retired dropped, definition retirement missed
```

Association states are ACTIVE=1, PENDING=2, BLOCKED=3. CHANGE_DEQUEUE slots
are port, previous state, current state, previous generation, current
generation. An unbound/ambiguous binding has generation zero. Current serial
zero means no current definition, with zero generation and UNBOUND state.
Queue fields are zero when queue-valid is false. Retirement accounting is
valid only for the original definition serial; invalid totals are zero.
All booleans are 0/1.
Integer domains are bounded by their native widths and fixed capacities;
full u64 IDs and retained loss/timing counters are not narrowed.

Stable service results are explicitly mapped: OK=0, EMPTY=1, NOT_OPEN=2,
DISCONNECTED=3, BUSY=4, QUEUE_FULL=5, FAILED=6, INVALID_ARGUMENT=7,
NOT_DEFINED=8, AMBIGUOUS=9, DATA_LOST=10, STALE=11, TABLE_FULL=12,
INSTANCE_FULL=13, ID_EXHAUSTED=14, CLEANUP_PENDING=15, CLEANUP_BLOCKED=16,
UNBOUND=17. EMPTY is the end of a live traversal or an empty shared dequeue;
NOT_DEFINED is absent unqualified definition GET. A mismatched or removed
expected serial is STALE. Public-ID exhaustion has its own result; native
serial/token exhaustion and unclassified native provisioning rejection use
FAILED. Capacity rejection occurs before native acquisition. Service
rejections are distinct from transport errors and successful inspection of
an unusable native permission.

## Public client and console

`orgos/midi.h` supplies definition NEXT/GET, key DEFINE, generation BIND,
REMOVE, OPEN, owner resource NEXT/GET, CLOSE and restricted CHANGE_DEQUEUE.
Types contain copied values and explicit transport/service/validity fields.
The reusable `runtime/midi_ports.c` codec checks lengths, canonical validity,
bounds, identities, binding/generation consistency and queue validity.
It includes only approved public/runtime headers and has no console policy.

Trusted boot policy grants the automatic console independent provisioning
and low-level observation authorities. Ordinary applications receive
neither implicitly. EL0 commands use live instance-bound grants and are:

```text
midi port list
midi port bind ID in|out GENERATION CABLE
midi port status ID
midi port clear ID
midi port open ID
midi port close ID
midi port close resource RESOURCE_ID
midi port resources
midi port resource RESOURCE_ID
midi port change ID
midi port dequeue ID
```

The console uses owner resource discovery instead of a lossy one-handle-per-
logical-ID array. It retains no authoritative ownership state. Close by
logical ID requires exactly one owned matching resource; multiple retained
incarnations require explicit resource ID. Discovery reconciles missing
acquisition replies or failed presentation. Complete checked parsing
precedes action; output failures propagate and do not imply rollback.
State, serial, native validity, loss, retirement and timing remain distinct.

Definitions, resources, native handles and session claims are trusted
service state, present in both firmware environments. The EL0 console
uses public clients; fixed development procedures use explicit native
setup with their declared ownership contracts. Neither image has a
privileged command interpreter. Verification and generation are
[application policy](midi-work.md). Native removal guards public
associations; private diagnostic permissions cannot operate a public
resource. See [MIDI I/O](midi-io.md).

Native operation timings exclude UART and outer transport copies. Inspection
time includes native reconciliation and validity queries; removal/definition
reply time is handler software duration. These are observed execution costs,
not hard deadlines. Bounded selection does not eliminate existing USB
hardware or diagnostic/UART foreground stalls. Physical boot, MIDI operation,
actual EL0 protection and latency require target execution. See
[build verification](testing.md#target-procedures-and-operation).
