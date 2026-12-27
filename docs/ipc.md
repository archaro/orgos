# Bounded synchronous IPC

Development procedures are selected at build time; the
[fixed catalogue](development-diagnostics.md) defines their execution and
ownership contracts.

OrgOS copies byte messages between the two static EL0 clients and trusted
kernel-owned endpoints executing at EL1. The transport is synchronous and
bounded. It does not communicate between independently scheduled user
processes or provide protected service processes, discovery, dynamic
registration, capabilities, queues, asynchronous calls or shared memory.

## Register ABI

Use the [system-call convention](syscalls.md), `svc #0`, with
`x8 = SYSCALL_IPC_CALL` (2). Constants are in
[`syscall_abi.h`](../src/syscall_abi.h) and
[`ipc_abi.h`](../src/ipc_abi.h); neither exposes a user C structure.

| Register | Meaning |
| --- | --- |
| x0 | Unsigned 64-bit endpoint identifier |
| x1 | Unsigned 64-bit endpoint operation |
| x2 | Numeric request user VA |
| x3 | Request length in bytes |
| x4 | Numeric reply user VA |
| x5 | Reply capacity in bytes |
| Returned x0 | Signed 64-bit status |
| Returned x1 | Actual reply length on success; zero on error |

IPC preserves x2-x30, SP_EL0, saved PSTATE and following-instruction ELR.
Statuses use the OrgOS namespace and
two's-complement 64-bit representation, independent of POSIX errno.

| Status | Value | Meaning |
| --- | --- | --- |
| OK | 0 | Complete successful operation |
| ENOSYS | -1 | Unsupported syscall or endpoint operation |
| EINVAL | -2 | Invalid empty-buffer representation or endpoint data |
| EFAULT | -3 | Invalid/inadmissible user-buffer extent |
| EMSGSIZE | -4 | Request length or reply capacity exceeds 256 |
| ENOENT | -5 | Reserved, unknown or unavailable endpoint |
| EACCES | -6 | Existing endpoint denies trusted sender |
| ENOBUFS | -7 | Complete reply does not fit capacity |

Request length, reply capacity and actual reply length are each bounded
by 256 bytes. Request/reply payloads are opaque bytes with arbitrary byte
alignment. An empty request requires VA zero; zero reply capacity requires
VA zero. Nonzero addresses accompanying zero sizes return EINVAL. Empty
ranges do not invoke user-memory validation/copy. The user-memory API
rejects zero-length transfers.

Request and reply extents may coincide or partially overlap. The complete
request is staged before endpoint execution or any reply publication, so
overlap never changes the request observed by the endpoint.

## Ownership and validation order

`syscall.c` delegates operation 2 to [`ipc_call()`](../src/ipc.h), passing
the kernel-established caller and captured six arguments. The transport
requires `el0_context_syscall_owned(caller)`: a pending, claimed request,
expired transition pointers, idle TTBR0, original sealed space and owned
private backing. Wrong, missing, unclaimed or completed claims reject the
kernel API with false before accessing caller memory. This is an internal
ownership rejection, not a second user-visible status convention. Such a
rejection on the already-admitted syscall path is a kernel invariant fault.

Caller identity never comes from an argument, message or address. Every
user-memory operation uses that same trusted identity. Endpoint IDs are
selectors, not authority. NOP is operation 0 and GET_CONTEXT_ID is
operation 1; unknown system-call numbers return ENOSYS.

After ownership, recoverable error precedence is deterministic:

1. Check both full-width sizes against their maxima: EMSGSIZE.
2. Check both empty-buffer/address conventions: EINVAL.
3. Resolve the full-width endpoint identifier: ENOENT.
4. Check endpoint availability: EACCES.
5. Validate the complete nonempty request for read access: EFAULT.
6. Validate the complete nonempty advertised reply capacity for write
   access: EFAULT, even if the eventual reply would be shorter or empty.
7. Stage the complete request and invoke the endpoint exactly once.
8. Check the returned status/length, then copy exactly the successful
   actual reply length and return through normal syscall completion.

Both extents are admitted before dispatch. For example, an oversized call
to an unknown endpoint returns EMSGSIZE; an unknown endpoint with an
invalid buffer returns ENOENT; a valid endpoint with an invalid reply
extent returns EFAULT before its operation runs. Conversions to `size_t`
occur only after the 256-byte bounds checks. Identifiers are never narrowed.

## Transport and endpoint boundaries

[`ipc.c`](../src/ipc.c) owns foreground claim validation, endpoint admission,
sequencing, staging and publication.
[`ipc_endpoints.c`](../src/ipc_endpoints.c) owns the static table, endpoint availability and exact lookup.
[`ipc_echo.c`](../src/ipc_echo.c) owns echo semantics. The kernel-private
descriptor/handler interface is in
[`ipc_internal.h`](../src/ipc_internal.h). Diagnostic tables cannot be
selected by an EL0 identifier or supplied through the production entry.
The shared transport core enforces foreground ownership for every table,
including internal fixtures; there is no unchecked transport entry.

Handlers receive only trusted sender identity, unsigned operation, const
kernel request bytes/length, writable kernel reply storage/capacity and
a status/actual-length return value. They receive no user addresses,
backing pointers, roots, mutable contexts or exception-frame pointers.
They must not retain either staging pointer after returning.

Separate automatic request and reply arrays consume 512 bytes of the
permanent 16 KiB EL1 stack, after temporary exception/transition frames
have expired. Both arrays are zeroed before handler execution. Only the
actual successful reply bytes leave this scope. A service claim serialises
foreground callers; a transport guard also rejects recursive/nested IPC.
There is no allocation or retained message storage. User memory is accessed
only through the [existing high-alias copy API](user-memory.md); no root
switch, direct user-VA dereference or separate copy implementation exists.

## Static echo endpoint

Endpoint 0 is reserved. Endpoint 1, `IPC_ENDPOINT_ECHO`, admits context
identities 0 and 1 explicitly. Operation 0, `IPC_ECHO`, returns the entire
request unchanged and its length, including empty requests. Unknown
64-bit operations return ENOSYS. Insufficient capacity returns ENOBUFS
before reply storage is modified. Echo has no persistent service effects.
The console, time, USB, memory and system endpoints are described below.
[USB and lower MIDI observations](usb-midi-observations.md) specify the
USB extensions and MIDI endpoint 7. There are no general endpoint handles.

## Raw console endpoint

`console_abi.h` is an assembler-compatible staged constants header:
endpoint 2 is `IPC_ENDPOINT_CONSOLE`; READ is `IPC_CONSOLE_READ` (0), WRITE
is `IPC_CONSOLE_WRITE` (1), and WRITE's reply size is 4. Endpoint
eligibility is independent of process position. The handler first requires
`terminal_syscall_authorized(sender)`: only the live granted APPLICATION
instance, suspended in SYSCALL with its owned claim, can operate it.
Selectors remain full-width. Echo operation 1 remains unsupported.

Generic transport validation/staging above is unchanged. Only afterward
does the console handler check resource authority, decode the operation
and validate its shape. Thus an invalid buffer returns EFAULT even for a
nonowner; valid buffers from a nonowner return EACCES before unknown or
malformed operation decoding. Authorization denial is observational: no
reconciliation, input discard or ownership mutation occurs.

| Operation | Request | Reply capacity | Successful reply |
| --- | --- | --- | --- |
| READ | Exactly empty | 0..256 | Available raw bytes, length 0..capacity |
| WRITE | 0..256 raw bytes | 4..256 | Exactly 4 little-endian count bytes |

READ rejects nonempty requests with EINVAL. Capacity zero consumes nothing;
otherwise it attempts at most capacity single-byte `uart_try_getc()` calls,
stopping on the first empty observation. Empty input succeeds with length
zero. Bytes are returned in receive order, preserving the unread suffix.
Concurrent arrivals may be included within this bounded sequence; there
is no atomic queue snapshot or interrupt-masked receive loop.

WRITE rejects capacity below four with ENOBUFS, even for an empty request,
before attempting output. It attempts at most request length single-byte
`uart_try_putc()` calls in order, stopping at the first full FIFO. It never
retries or skips the blocked byte. Empty requests make no UART access.

The accepted count n is in 0..request length, explicitly encoded as
`n & 255`, `(n >> 8) & 255`, `(n >> 16) & 255`, `(n >> 24) & 255`.
For example seven is `07 00 00 00`; 256 is `00 01 00 00`. Full, partial
and zero progress all succeed with IPC result length 4. Retry only the
unaccepted suffix beginning at n. Acceptance means submission to UART DR
after observing FIFO space, not physical transmission, external reception
or terminal rendering. There is no software TX queue.

Unknown operations return ENOSYS. Every ordinary rejection precedes UART
effects, publishes no reply bytes and leaves authority/peer state alone.
Success publishes only the actual reply, preserving unused capacity.
Consumed READ bytes and accepted WRITE prefixes are irreversible, including
across application termination/fault/reset or terminal revocation. An
unexpected post-validation publication failure retains the fatal transport
invariant policy: no rollback or handler retry is promised.

All eight bits are raw data, including NUL, CR, LF, DEL, escape and high-bit
bytes. There is no echo, CRLF conversion, terminator, filtering, editing,
buffering by line or command interpretation. Interactive editing and
presentation belong exclusively to the authorized EL0 application.
[Terminal ownership](terminal.md)
defines grants and safe recovery. The [public console
API](application-runtime.md#bounded-raw-console-api) encapsulates these
operations; the [EL0 console](terminal.md#application-input-and-trusted-output)
uses these public calls.

## Time endpoint

`time_abi.h` supplies assembler-compatible staged constants: endpoint 3 is
`IPC_ENDPOINT_TIME`, operation 0 is `IPC_TIME_GET_UPTIME`, and
`IPC_TIME_UPTIME_REPLY_SIZE` is 8. Endpoint eligibility is independent of
process-table position. The handler independently requires a trusted live
APPLICATION caller: nonzero current instance, SYSCALL state, no kernel
execution failures and an owned foreground syscall claim. DIAGNOSTIC trap
workloads receive EACCES; the embedded C diagnostic admitted as APPLICATION
is eligible. Neither terminal ownership nor an application name grants
eligibility.

After unchanged generic transport validation and staging, precedence is:
APPLICATION eligibility (EACCES), full-width operation recognition
(ENOSYS), exactly empty request (EINVAL), then capacity at least eight
(ENOBUFS). All ordinary errors have zero reply length and publish no bytes.
Larger valid capacities are accepted; only eight bytes are published,
leaving unused capacity unchanged.

Success returns an unsigned 64-bit little-endian count of microseconds
since the counter observation in `timer_init()` at OrgOS startup. Zero is
valid. Subtraction wraps modulo 2^64; this is not wall-clock, firmware or
application-lifetime time. The handler validates first, calls the existing
`timer_uptime_us()` once, then encodes eight bytes into staging storage.
The timer's high-low-high consistency retry handles counter rollover; it
does not deliberately wait for elapsed time. No fixed iteration count or
absolute elapsed-time guarantee is imposed. There is no retained endpoint
state, terminal I/O, recursive service call or new syscall operation.
The public [time client](application-runtime.md#uptime-api) owns decoding;
the EL0 frontend formats locally.

## USB automatic-enumeration status

Endpoint 4 (`IPC_ENDPOINT_USB`), operation 0 (`IPC_USB_GET_AUTO_STATUS`),
accepts an exactly empty request and returns exactly 20 bytes.
`usb_abi.h` stages assembler-compatible identifiers, offsets, reply size
and stable enumeration result constants. Operation 1 is the separately
authorized policy setter described below. GET needs no policy grant.

| Offset | Size | Field |
| --- | --- | --- |
| 0 | 1 | Enabled, exactly 0 or 1 |
| 1 | 1 | Pending, exactly 0 or 1 |
| 2 | 1 | Last-result valid, exactly 0 or 1 |
| 3 | 1 | Reserved, zero |
| 4 | 4 | Attempts, uint32 little-endian |
| 8 | 4 | Successes, uint32 little-endian |
| 12 | 4 | Failures, uint32 little-endian |
| 16 | 4 | Last result, uint32 little-endian; zero when invalid |

Enabled is admission policy, not hardware health or ownership. Pending is
scheduler bookkeeping, not a hardware-busy flag, port census or admission
guarantee. Attempts count automatic invocations that consume their observed
request; successes/failures classify those invocations. Counters wrap
modulo 2^32. Do not infer additional counter relationships. Last-result
validity starts false and becomes sticky at the authoritative counted-result
update, independently of counter wrap. Manual enumeration, policy changes
and uncounted admission work do not make it valid.

The service explicitly translates private enumeration outcomes into these
stable `IPC_USB_ENUM_*` values, preserving numeric gaps:

| Value | Suffix / meaning |
| --- | --- |
| 0 | OK |
| 1 | NOT_READY |
| 2 | ALREADY_ATTEMPTED |
| 6 | PORT_FAILED |
| 7 | DEVICE_NOT_FOUND |
| 9 | UNSUPPORTED_SPEED |
| 10 | RESET_FAILED |
| 11 | SLOT_FAILED |
| 12 | PREPARE_FAILED |
| 13 | ADDRESS_FAILED |
| 14 | DESCRIPTOR_FAILED |
| 15 | MPS_FAILED |
| 16 | CONFIG_FAILED |
| 17 | PARSE_FAILED |
| 18 | SET_CONFIG_FAILED |
| 19 | VERIFY_CONFIG_FAILED |
| 20 | BULK_CONFIG_FAILED |
| 21 | SET_INTERFACE_FAILED |
| 22 | MIDI_QUIRK_FAILED |
| 23 | DEBOUNCE_FAILED |
| 0xffffffff | UNRECOGNIZED internal outcome; never success |

Validity is independent of the code: invalid observations encode zero;
valid unfamiliar codes remain usable as numeric results.

Every configured process slot has the same endpoint eligibility. Time and
USB share the same private, observational APPLICATION eligibility
predicate, preserving the time contract. No terminal ownership, application
name or administrative authority is required. Generic transport
validation/staging is unchanged. Handler precedence is eligibility
(EACCES), full-width operation (ENOSYS), empty request (EINVAL), capacity
at least 20 (ENOBUFS), then snapshot (ENOENT if unavailable). Ordinary
errors publish nothing and return length zero. Larger valid capacities are
accepted; unused bytes remain unchanged.

The handler obtains one foreground-serialized `usb_auto_enum_get_info()`
snapshot and encodes only scalar fields. It performs no hardware polling,
enumeration, recovery, allocation, scheduler mutation or extra service
pass. Hardware availability is not an admission gate. The public
[USB client](application-runtime.md#usb-status-api) owns wire decoding.
The EL0 frontend formats this authoritative snapshot locally.

## USB policy modification

Endpoint 4, operation 1 (`IPC_USB_SET_AUTO_ENABLED`), requires exactly one
request byte: 0 disables automatic enumeration; 1 enables it. Every other
value and every other length is invalid. Success returns zero actual reply
bytes, accepting any transport-valid capacity, including zero. GET and its
20-byte reply remain unchanged.

Generic transport checks retain their precedence, including validation of
the complete advertised reply extent before dispatch, even for empty SET
replies. Within the handler: APPLICATION eligibility (EACCES), full-width
operation recognition (ENOSYS), independent USB policy authority for SET
(EACCES), then operation payload validation (EINVAL), and GET capacity
validation (ENOBUFS). Unknown operations require no policy grant.
Unauthorized recognized SET returns EACCES before payload errors. All
ordinary errors precede mutation and publish no reply bytes.

Only a trusted, instance-bound grant permits SET. The private
`usb_policy_authority` module owns one context/nonzero-instance association;
it is independent of terminal ownership and is not general USB or system
administration authority. Authorization is observational and checks the
trusted sender, matching current instance and existing APPLICATION syscall
eligibility. A stale record cannot authorize a replacement before cleanup.
The [trusted boot policy](console-supervisor.md#trusted-boot-policy)
describes independent grant admission and native cleanup. No privileged
interactive launch option remains.
There is no application grant/revoke operation or caller-supplied identity.
The domain uses a shared trusted instance association, with explicit
revocation inside termination and successful reset/replacement. Permission
denial never depends on later console reconciliation. Reclamation and reuse
follow the [instance lifetime barrier](instance-lifetime.md).

After validation, SET calls `usb_auto_enum_set_enabled()` exactly once.
Disabling preserves existing devices and pending port requests. Enabling,
including repeated enabling, requests another admission check under existing
resource/lifecycle gates. No enumeration, recovery, hardware transfer or
recursive foreground service runs inside the handler. Success means policy
applied, not device enumeration or hardware completion.

The global policy persists through EXIT, fault, reset and grant revocation.
Neither authority cleanup nor session completion restores a previous value.
Unexpected post-validation failures retain the fatal invariant policy;
there is no transactional rollback or automatic mutation retry.

## Memory information endpoint

Endpoint 5 provides public aggregate memory observations and separately
authorized address-bearing startup/inventory records. It uses an independent
live instance-bound memory-observation grant, never terminal ownership or
USB permission. Calls use cached startup observations, immutable validated
inventories and authoritative live page/MMU accounting, without mailbox work.
The [complete memory wire contract](memory-information.md) defines operation
numbers, exact sizes, encoding, availability, bounds and error precedence.
The public `orgos/memory.h` client validates and decodes without presentation.

## Publication and failures

Success writes exactly the actual reply length, preserving surrounding
bytes and unused capacity. A zero-length success changes no caller bytes.
Recoverable errors return length zero and publish no staging bytes. The
caller remains resumable, the peer remains unchanged, and the existing
claim is completed once. Pre-dispatch rejection prevents endpoint effects;
errors after dispatch do not imply transactional rollback of arbitrary
future endpoint side effects. Endpoints own those operation contracts.

Invalid handler statuses, impossible lengths (including a nonzero length
on error), recursive IPC or failed copies after successful validation are
trusted kernel invariant violations. The production wrapper reports the
invariant and takes the existing fatal kernel-panic path. It never
truncates, retries or publishes a reply for an invalid handler result.
Post-validation copy failure is unexpected under static immutable mappings
and a synchronous claim; a handler cannot be assumed safe to retry.

## Operational diagnostics

The fixed `ipc` procedure and The fixed `ipc-integration` procedure require
both contexts EMPTY and healthy idle mappings. They own their admitted
contexts and release claims before resetting those slots. Failures remain
recorded across cleanup; production kernel invariant failures remain fatal.

The fixed `ipc` procedure exercises transport and service operations using
real syscall claims. It briefly changes the global USB
automatic-enumeration policy and restores the initial enabled setting
through the normal setter. Enabling requests reconsideration; pending flags
and deadlines are not restored. The procedure's synthetic service arguments
are separate from application requests issued through the public runtime.
An application whose real syscall received a substituted result is reset
before another test phase; the diagnostic does not resume that altered
application continuation.

The fixed `ipc-integration` procedure uses resumed EL0 clients and the
production echo endpoint. See its [execution contract](ipc-integration.md).
Neither procedure changes endpoint registration or exposes its private
fixtures through IPC.

## Foreground service constraints

The production table contains echo, console, time, USB, memory, system
and MIDI observation/resource/I/O endpoints.
Descriptors are trusted static kernel definitions, not dynamically
registered user capabilities. An additional endpoint needs explicit
operation, caller admission, message and side-effect contracts. A numeric
selector alone confers no authority.

Handlers run synchronously at EL1 in the serial foreground path. They must
finish bounded work: waiting indefinitely for interactive input would stop
USB/MIDI and console servicing. There is no asynchronous IPC, blocking
service process or automatic client resumption. MIDI event, short-message
and SysEx operations use explicit instance-owned resource/session IDs.
Console calls use the bounded raw protocol above; they never wait for input
or output space. USB hardware requests adopt work for later foreground
execution rather than waiting under the IPC claim.

## Application-facing wrapper

`orgos_ipc_call` supplies the existing six-argument ABI through the reusable
[C interface](application-runtime.md). It canonicalises ignored empty
pointers to VA zero, otherwise preserves full-width values and leaves all
validation and staging here. It does not allocate, stage, copy or add errno.

## System information and narrow control endpoint

Endpoint 6 uses named structured observations and IRQ observation/audit
controls. Public decoded summaries exclude raw registers, physical/virtual
addresses and architectural frames. Restricted records reuse the instance-
bound low-level observation grant; IRQ and profiling controls require
independent grants. IRQ arming/clearing runs only after claim release and
fresh idle-regime validation. No handler waits for hardware or initiates USB
transfers. Complete byte layouts, operation numbers, sources, lifetime and
error precedence are in [system information](system-information.md).

## USB and lower MIDI observation contracts

Endpoint 4 operations 2..24 and endpoint 7 operations 0..4 are specified
in [USB and lower MIDI observations](usb-midi-observations.md), including
complete field order, authority, identity, cache and history contracts.
Endpoint 4 operations 0 and 1 above retain their existing ABI and grants.

## Authorized subsystem policy

USB operations 0/1 retain the contracts above. MIDI endpoint 7 operations
5..7 add public aggregate attachment status, independently authorized
policy changes and restricted last-generation detail. System endpoint 6
operation 38 configures MSI service under its own live-instance grant.
See [subsystem policy](subsystem-policy.md) for complete wire layouts,
transition outcomes, owner execution, persistence and disclosure contracts.

## USB hardware-request operations

Endpoint 4 selectors 25..33 provide target identity, enumeration/recovery/
refresh adoption, retained inspection/discovery, acknowledgement and timing.
Operations 0..24 retain their existing assignments and contracts. Adoption
performs no hardware I/O; the trusted USB foreground owner executes after
claim release. Independent `usb-hardware` authority is required to adopt;
`memory-observe` permits administrative inspection but no mutation.
See the [request contract](usb-hardware-requests.md) for wire fields,
identity and lifetime details.

## Public MIDI definition and resource operations

Endpoint 7 selectors 8..17 extend existing observation/policy selectors
0..7. The [MIDI resource contract](midi-resources.md) defines every byte,
stable result, validity field and independent permission. Definitions are
public; provisioning and destructive shared-history dequeue require the
live `midi-provision` grant. Resource operations use trusted exact instance
ownership and boot-unique IDs, without exposing native handles or tokens.
New replies distinguish service result from validity, while existing
observation headers retain their established meaning. Resource cleanup
participates directly in reset and replacement-admission barriers.

## Process-capacity independence

Endpoint admission requires an enabled endpoint, exact foreground syscall
ownership, a valid live instance, healthy state and an APPLICATION or
DIAGNOSTIC workload. The private diagnostic table can disable a row to
exercise admission rejection. It contains no process-slot masks. Ordinary
handlers retain their workload restrictions, independent administrative
grants, terminal/resource ownership and request/reply validation. Endpoint
availability grants no domain authority. High-slot callers use the same
transport, copies and error semantics as every other slot.

## Structured application and process observation

`ipc_process.c` serves catalogue and process queries on the existing system
endpoint. Discovery returns copied associations; inspection requires an
exact nonzero instance. Physical addresses and exception records retain
independent observation-grant checks. Invalid requests publish nothing;
nonavailable observation replies zero their payload. See the
[wire and console contract](process-observation.md). No service observation
creates a process, selects execution or assigns authority.
