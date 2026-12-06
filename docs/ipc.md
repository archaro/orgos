# Bounded synchronous IPC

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
4. Evaluate its sender admission mask: EACCES.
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

[`ipc.c`](../src/ipc.c) owns sequencing, staging and publication.
[`ipc_endpoints.c`](../src/ipc_endpoints.c) owns the static table, exact
lookup and sender-mask admission. [`ipc_echo.c`](../src/ipc_echo.c) owns
echo semantics. The kernel-private descriptor/handler interface is in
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
The separate console endpoint is described below. There are no MIDI/USB
endpoints or general endpoint handles.

## Raw console endpoint

`console_abi.h` is an assembler-compatible staged constants header:
endpoint 2 is `IPC_ENDPOINT_CONSOLE`; READ is `IPC_CONSOLE_READ` (0), WRITE
is `IPC_CONSOLE_WRITE` (1), and WRITE's reply size is 4. The existing static
mask admits IDs 0 and 1. The handler first requires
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
buffering by line or command interpretation. The EL1 diagnostic editor
retains its separate presentation. [Terminal ownership](terminal.md)
defines grants and safe recovery. The [public console
API](application-runtime.md#bounded-raw-console-api) encapsulates these
operations; an interactive EL0 console remains unimplemented.

## Publication and failures

Integrated [terminal acceptance](terminal.md#integrated-service-acceptance)
exercises live nonowner rejection with genuine application requests and
claims, including invalid-buffer EFAULT before EACCES. The owner consumes
the original binary input afterward; external capture checks absence of
peer output. Reset/reuse checks a real replacement claim while the stale
association remains recorded. No transport or admission rules are changed
to create these tests.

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

## Focused transport diagnostic

`ipc test` requires both contexts EMPTY and healthy idle mappings. Existing
workloads/results cause refusal; the command resets only its test-owned
slots and releases their claims on normal/recoverable failure paths.

Each case uses a minimal real EL0 SVC to establish a captured IPC request.
The assertions then run at EL1 through the production transport core and
copy API. Both contexts also exercise the production syscall-to-echo route.
This is synthetic transport coverage using real trap setup, not a client
workload observing replies after EL0 re-entry or comprehensive ABI/isolation
integration. The test never resumes the trap's following BRK instruction.

Coverage includes binary/maximum/empty/unaligned/overlapping messages,
first/last bytes, identical VAs with distinct caller data, exact and larger
capacities, identifier/size truncation cases, deterministic error precedence,
independent invalid request/reply extents, complete-capacity checks and
whole-page caller/peer guard comparisons. Per-call dispatch observations
and private handler counters verify whether dispatch occurred. Existing
syscall tests use operation 4 as the unknown small number; 3 is EXIT.

Kernel-only fixtures exercise admission denial, handler errors after staging
writes, malformed status/length, shorter and zero replies, zero-initialized
unwritten reply bytes and nested-call rejection. They use the same checked
core but are absent from the production endpoint namespace. Invalid handler
outcomes are observed before the fatal wrapper so the diagnostic can finish;
this does not claim dynamic testing of kernel panic/recovery.

Ownership checks cover invalid IDs, inactive/faulted contexts, pending but
unclaimed calls, wrong claims, completed calls and reset/reuse. RUNNING,
active-transition and impossible post-validation copy failures are
source-inspected only, with no exception-handler test hook. Build results,
target synthetic results and physical USB-MIDI delivery remain separate.
See [exact Pi commands](higher-half-testing.md#acceptance-application).

## Application buffer transport cases

`ipc test` also admits both contexts through production application
admission and executes a genuine NOP to establish its caller's suspended
syscall and foreground claim. It then invokes the same internal checked
transport with synthetic EL1 IPC arguments, production echo and the existing
private failure fixture. It never edits saved frames to fabricate ownership,
never resumes an overwritten stack and completes/releases its own claim.
These transport cases select the default application mode.

For both IDs, cases cover constants-to-data/stack replies, data requests,
forward/backward/exact overlaps and failure after staged reply writes.
Whole-page caller/peer data and stack models verify exact reply bytes,
unchanged guards/unused capacity and original staged-request semantics.
Full saved-frame and lifecycle comparisons check peer and claim preservation.
Invalid requests/replies cover both executable regions, constant padding,
writable/stack ends and physical aliases. In particular, capacity two at a
region's last byte rejects before dispatch even when the prospective echo
reply is only one byte. Per-transfer invocation counts must be zero for
these EFAULT cases. Diagnostic requests from application constants/data
still reject. Existing size, admission, precedence and malformed-handler
cases remain intact.

These are application-owned kernel-side transport checks. Their captured
application operation is NOP; IPC arguments come from the test, not an
EL0-originated IPC call. They do not prove resumed application reply
consumption. The resumed integration clients below retain their existing
actual EL0-originated IPC coverage through diagnostic stack buffers.

## Resumed EL0 clients

`ipc integration` separately exercises request generation, actual resumed
EL0 status/reply/guard verification, register preservation and two-client
isolation through `syscall_resume()` and the production echo endpoint.
It includes asymmetric stepping, fault containment and context reuse.
The [client diagnostic guide](ipc-integration.md) describes its records,
resource bounds and verification oracles. `ipc test` retains its focused
EL1 transport checks and private malformed-handler/admission fixtures.

## Foreground service constraints

The production table contains echo and console endpoints. Descriptors
are trusted static kernel definitions, not dynamically registered user
capabilities. An additional endpoint needs explicit operation, caller
admission, message and side-effect contracts; a numeric selector alone
confers no authority.

Handlers run synchronously at EL1 in the serial foreground path. They must
finish bounded work: waiting indefinitely for interactive input would stop
USB/MIDI and console servicing. There is no asynchronous IPC, blocking
service process or automatic client resumption. This transport supplies no
EL0 binding for the production MIDI API. Console calls use the bounded raw
protocol above; they never block for input or output space.

The separate `el0ctx application execution` diagnostic exercises actual
independent C IPC_CALLs, including direct constant requests, global/stack
replies, staged overlap and invalid buffer errors. C verifies status, result
and bytes after resumption. See [execution
acceptance](application-execution.md).

## Application-facing wrapper

`orgos_ipc_call` supplies the existing six-argument ABI through the reusable
[C interface](application-runtime.md). It canonicalises ignored empty
pointers to VA zero, otherwise preserves full-width values and leaves all
validation and staging here. It does not allocate, stage, copy or add errno.
The existing raw diagnostics still test noncanonical arguments and error
precedence independently of this typed convenience interface.
