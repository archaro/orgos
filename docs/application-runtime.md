# Application-facing syscall and IPC interfaces

OrgOS applications can use typed C calls through `userspace/include/orgos/`.
These interfaces encapsulate the existing [register-level ABI](syscalls.md)
and service protocols without scheduling or new lifecycle mechanisms.
[Reusable startup](application-startup.md) supports ordinary `int main(void)`
and completion through EXIT. The public console API uses the existing raw
console IPC service. The [console client](terminal.md#application-input-and-trusted-output)
uses it for cooperative input and output. Startup process arguments and a
complete C runtime remain unimplemented. Shared formatting and local console
parsing are described in [freestanding support](freestanding-support.md).

## Public interface

`runtime.h` defines `orgos_status_t` as int64_t, exposes the staged existing
SYSCALL status constants and declares nonreturning application termination.
`syscall.h` adds the basic calls; `ipc.h` adds the staged IPC identifiers and
byte-buffer call. All use the OrgOS-owned freestanding types.

```c
typedef int64_t orgos_status_t;
typedef struct {
  orgos_status_t status;
  uint64_t context_id;
} orgos_context_result_t;
typedef struct {
  orgos_status_t status;
  size_t length;
} orgos_ipc_result_t;

orgos_status_t orgos_nop(void);
orgos_context_result_t orgos_get_context_id(void);
orgos_ipc_result_t orgos_ipc_call(uint64_t endpoint, uint64_t operation,
    const void *request, size_t request_length,
    void *reply, size_t reply_capacity);
_Noreturn void orgos_exit(int status);
```

Statuses retain the existing signed SYSCALL values; there is no second
error-number namespace or errno state. NOP and GET_CONTEXT_ID submit six
zero arguments. Context ID is meaningful only on SYSCALL_OK. Zero is a valid
ID, and the interface retains the full uint64_t result rather than assuming
the current two-slot implementation. Error results are zero.

IPC preserves full-width endpoint/operation identifiers and size_t lengths.
A zero request length transmits request VA zero regardless of the ignored
pointer; zero reply capacity likewise transmits reply VA zero. Nonempty
pointers convert through uintptr_t without narrowing. No payload is copied,
allocated or staged by the wrapper. Successful reply length retains the
full result width; errors expose zero length.

The kernel remains the only authority for endpoint existence, sender
admission, operations, size limits, complete ranges, ownership, overlap and
error precedence. The existing 256-byte request/reply bounds, complete
advertised-capacity validation and staged overlap semantics are unchanged.
Typed empty-pointer canonicalisation is intentionally different from a
noncanonical raw register request.

`orgos_exit` sign-extends the 32-bit C int through int64_t to the uint64_t ABI
argument and submits SYSCALL_EXIT with every other argument zero. It supplies
no context ID. A negative or other nonzero exit status is successful normal
completion, retained by the existing kernel-owned terminating path. The
function cannot return. If the syscall unexpectedly returns, the production
wrapper executes a defensive synchronous trap; target inspection establishes
BRK #1000. Such a fault is not successful EXIT. It neither spins nor creates
a second completion mechanism.

## Bounded raw console API

Include `orgos/console.h` independently of the other OrgOS headers:

```c
typedef struct {
  orgos_status_t status;
  size_t count;
} orgos_console_result_t;

orgos_console_result_t orgos_console_read(void *buffer, size_t capacity);
orgos_console_result_t orgos_console_write(const void *buffer, size_t length);
```

Each invocation makes exactly one `orgos_ipc_call()` to console endpoint 2,
READ 0 or WRITE 1, using the staged protocol constants. Pointers and sizes
pass through without narrowing, local validation or truncation. The kernel
enforces the 256-byte operation limits and the live trusted terminal grant.
Linking the API grants no terminal authority. There are no internal retries,
polling, request splitting or write-all helpers.

READ sends an empty request and the caller's buffer/capacity. Successful
actual reply length becomes count, after checking it is no greater than
capacity. WRITE sends the caller's bytes with a local four-byte reply. It
requires exactly four successful reply bytes and explicitly decodes an
unsigned little-endian accepted count, checking it does not exceed length.
IPC reply length is not the accepted count. Both empty operations still
make IPC calls and require authorization. The existing IPC wrapper
canonicalizes ignored non-NULL pointers to VA zero for zero-sized extents.

Complete, partial and zero progress all return SYSCALL_OK. READ count means
bytes returned in the supplied buffer. WRITE count means bytes accepted by
the service, not physical transmission or external delivery. A caller can
accumulate input by advancing its destination by count, or continue a
successful partial write with only the unaccepted suffix. For example,
one explicit application step can perform:

```c
#include <orgos/console.h>

static const char message[] = "Ready\r\n";
static size_t sent;

orgos_status_t send_one_step(void) {
  orgos_console_result_t r = orgos_console_write(
      message + sent, sizeof(message) - 1 - sent);
  if (r.status == SYSCALL_OK)
    sent += r.count;
  return r.status;
}
```

Return to the coordinator between attempts, including zero progress. On
error, stop this sequence rather than blindly resending its current suffix.
All lengths are explicit raw byte counts: no echo, CRLF conversion, NUL
termination, filtering, string scanning, escape interpretation or editing
is performed by either wrapper.

Ordinary IPC errors propagate the signed status with count zero, without
decoding unavailable WRITE reply data. An impossible successful response
(READ length beyond capacity, WRITE reply length other than four, or an
accepted count beyond length) returns client-side EINVAL/count zero.
This protocol failure can occur after input was consumed or output
accepted. In particular, malformed WRITE replies give no trustworthy retry
position, and malformed READ replies do not prove that input was untouched.
Because public EINVAL does not distinguish these cases, treat unsuccessful
results conservatively. The wrappers never retry or promise rollback. The
kernel's existing fatal publication-invariant policy is unchanged.

## Uptime API

Include `orgos/time.h` independently:

```c
typedef struct {
  orgos_status_t status;
  uint64_t microseconds;
} orgos_uptime_result_t;

orgos_uptime_result_t orgos_get_uptime(void);
```

The native C result is not the wire format. Each invocation makes exactly
one `orgos_ipc_call()` to time endpoint 3, operation 0, with an empty
request and a local eight-byte reply. Eligible APPLICATION callers need
no terminal grant. Success requires exactly eight actual reply bytes,
decoded explicitly as unsigned little-endian microseconds since
`timer_init()` at startup, modulo 2^64. Successful zero is valid.

Ordinary errors propagate their signed status with microseconds zero,
without decoding. An impossible successful length returns EINVAL and
zero. Callers must check status; no automatic retries, allocation, hidden
output, wall-clock interpretation or narrowed time value are provided.
The [IPC contract](ipc.md#time-endpoint) defines eligibility and precedence.

## USB status API

Include `orgos/usb.h` independently. It exposes the staged `IPC_USB_ENUM_*`
result constants and these native C types, without private USB headers:

```c
typedef struct {
  bool enabled, pending, last_result_valid;
  uint32_t attempts, successes, failures, last_result;
} orgos_usb_auto_info_t;
typedef struct {
  orgos_status_t status;
  orgos_usb_auto_info_t info;
} orgos_usb_auto_result_t;

orgos_usb_auto_result_t orgos_usb_get_auto_status(void);
```

One IPC call submits an empty request to endpoint 4, operation 0, with a
local 20-byte reply. It requires exactly 20 successful bytes, three boolean
encodings of 0/1, reserved zero and last-result zero when validity is false.
Integers decode explicitly as little-endian. No inferred counter relation
or known-result-code restriction is imposed. These native types are not
wire structures. See the
[wire contract](ipc.md#usb-automatic-enumeration-status)
for scheduler meanings, validity and stable result-code assignments.

Ordinary errors propagate signed status with all information zero/false,
without decoding. Any malformed successful reply returns EINVAL with all
information zero/false; no partial result escapes. There are no retries,
hidden output or policy effects. Eligible APPLICATION callers need neither
terminal ownership nor USB policy authority.

The same header exposes:

```c
orgos_status_t orgos_usb_set_auto_enabled(bool enabled);
```

SET makes one IPC call to endpoint 4, operation 1, with one canonical byte
(0/1), NULL reply and zero capacity. It requires an independent live USB
policy grant; linking or terminal ownership grants no permission. Ordinary
errors propagate unchanged; successful completion requires reply length
zero, otherwise the client returns EINVAL. It never retries or performs a
compensating change. A malformed successful response may follow an applied
change, so an error is not a general unchanged-policy guarantee. An explicit
subsequent status query can observe current policy. Success applies persistent
global policy, not hardware enumeration or completion.

## Private bridge and compiler contract

`userspace/runtime/internal.h` declares the internal two-word signed-status
and unsigned-result aggregate and `orgos_syscall_raw`. It is absent from
public headers and is an approved dependency only of runtime source files.
The public wrappers contain ordinary external calls, without pure/const
attributes or architecture-specific inline assembly. Ordinary call effects
allow the resumed C caller to observe IPC replies in nonvolatile buffers.
The kernel's stronger returning-syscall register preservation remains
separate from ordinary C caller-saved register rules.

`userspace/runtime/syscall.S` receives seven integer arguments using
[AAPCS64][aapcs]. It moves operation x0 to x8 and arguments x1..x6 to x0..x5,
executes `svc #0` and returns the two-word aggregate in x0/x1. The bridge is
36 bytes, does not change SP or any callee-saved register, and preserves LR
for its ordinary RET. It uses no FP/SIMD state or stack storage.

The private runtime header asserts the int32/LP64 model, register-width
types and internal aggregate layout. The [compiler trap facility][gcc-trap]
implements defensive termination failure.

[aapcs]: https://github.com/ARM-software/abi-aa/blob/main/aapcs64/aapcs64.rst
[gcc-trap]: https://gcc.gnu.org/onlinedocs/gcc/Other-Builtins.html

## Memory information API

Include `orgos/memory.h` without console or private memory-management headers.
`orgos_memory_get_summary()` retrieves public aggregates. The startup-address
getter and four indexed FDT/processed bank/reservation getters require an
independent observation grant. Each performs one endpoint-5 call, validates
the exact shape and decodes little-endian fields without native casts.
Results separate call status, malformed-reply detection and observation
validity or PRESENT/END/UNAVAILABLE. They do not print, allocate, traverse or
retry. See [memory information](memory-information.md) for the complete
interface and wire/disclosure contract.

## System information API

Include `orgos/system.h` for typed endpoint-6 getters and narrow IRQ/audit
request helpers. Each performs one explicitly encoded call and validates
transport, exact reply shape, canonical scalars, result tags and relevant
identity/extent rules. Results separate call status, malformed replies and
AVAILABLE/UNAVAILABLE/END/STALE/ABSENT. The client has no console dependency,
printing, traversal or retry. Control acceptance is not deferred completion.
See [system information](system-information.md) for the complete contract.

## Build, ownership and namespace

The runtime sources are independently implemented MIT-licensed OrgOS code,
using documented ABI and compiler contracts. No third-party wrapper, compiler-header source or
support archive is incorporated.

Both application configurations explicitly list `common/memory.c`,
`common/format.c`, `userspace/runtime/start.S`, `syscall.S`, `syscall.c`,
`ipc.c`, `console.c` and `time.c`, `usb.c`, `memory.c`, `system.c` in
USER_RUNTIME_SOURCES. The build retains isolation, `-nostdinc`, explicit
owned/staged include paths, general-register-only and strict-alignment
compilation, and independent ELF linking. No kernel object, privileged
function address, library-search path or libgcc archive resolves
application calls. The existing selected-image publication contract
remains.

The input validator admits the public OrgOS headers and exact runtime
sources, including optional start.S. It admits `internal.h` only for those
runtime inputs. Kernel-private and unrelated external dependencies still
reject. Dependency files track
public and internal headers; unchanged builds do not relink. Generic image
metadata remains independent of wrapper names or workload behavior.

## USB and lower MIDI observations

`<orgos/usb.h>` and `<orgos/midi.h>` expose named typed observation calls
independent of console presentation. A call status (including malformed
reply indication), observation result and information record are separate.
See [the complete contracts](usb-midi-observations.md) for exact operation
shapes, record/generation identity, restricted authority, cached freshness,
history bounds and queue/payload disclosure. The shared codec is private
runtime infrastructure, not a public generic operation or execution API.
Public definition/resource clients provide instance-owned permissions;
event, short-message and SysEx clients use those exact resource/session
IDs. Native handles never cross the boundary. See
[MIDI resources](midi-resources.md) and [I/O](midi-io.md).

## Subsystem policy clients

USB automatic-enumeration clients use their endpoint-4 contracts. Public
`orgos_midi_get_auto_status` observes aggregate policy/progress;
`orgos_midi_set_auto_enabled` requires a MIDI-policy grant, and
`orgos_midi_get_auto_detail` requires observation authority. The system
client `orgos_system_set_msi_mode` requires independent MSI authority and
returns availability separately from rejection, failure, verified disable,
already-disabled state or uncertain disarming. No client prints or retries
mutations. See [policy contracts](subsystem-policy.md) for wire fields,
owner timing and boot-lifetime persistence after caller termination.
