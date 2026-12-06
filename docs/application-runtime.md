# Application-facing syscall and IPC interfaces

OrgOS applications can use typed C calls through `userspace/include/orgos/`.
These interfaces encapsulate the existing [register-level ABI](syscalls.md);
they do not add operations, endpoints, scheduling or lifecycle mechanisms.
[Reusable startup](application-startup.md) supports ordinary `int main(void)`
and completion through EXIT. The public console API uses the existing raw
console IPC service. Argument processing, an interactive console application
and a complete C runtime remain unimplemented.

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
noncanonical raw register request. Existing raw-ABI negative tests remain.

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
for its ordinary RET. It uses no FP/SIMD state or stack storage. Its private
resume-site symbol supplies acceptance-specific observation metadata, not
generic image validity or a public runtime interface.

The private runtime header asserts the int32/LP64 model, register-width
types and internal aggregate layout. The [compiler trap facility][gcc-trap]
implements defensive termination failure.

[aapcs]: https://github.com/ARM-software/abi-aa/blob/main/aapcs64/aapcs64.rst
[gcc-trap]: https://gcc.gnu.org/onlinedocs/gcc/Other-Builtins.html

## Build, ownership and namespace

The runtime sources are independently implemented MIT-licensed OrgOS code,
using documented ABI and compiler contracts. No third-party wrapper, compiler-header source or
support archive is incorporated.

The acceptance configuration explicitly lists `common/memory.c`,
`userspace/runtime/syscall.S`, `syscall.c`, `ipc.c` and `console.c` in
USER_RUNTIME_SOURCES. The build retains selected-application isolation,
`-nostdinc`, explicit owned/staged include paths, general-register-only and
strict-alignment compilation, and independent ELF linking. No kernel object,
privileged function address, library-search path or libgcc archive resolves
application calls. The existing selected-image publication contract remains.

The input validator admits the four public OrgOS headers and exact runtime
sources, including optional start.S. It admits `internal.h` only for those
runtime inputs. Kernel-private and unrelated external dependencies still
reject. Dependency files track
public and internal headers; unchanged builds do not relink. Generic image
metadata remains independent of wrapper names and acceptance behaviour.

## Focused acceptance mode

`el0ctx application runtime` requires both static contexts EMPTY and idle
mappings. It uses the existing private acceptance control record and shared
diagnostic snapshots, owns only its test instances and leaves both EMPTY.
It executes the public C interfaces in ACCEPTANCE_WRAPPERS mode; the default
calculation, original NOP/BRK entry, raw bridge, IPC/fault modes and raw EXIT
aggregate remain separately available and retain their assertions.

Each instance makes nine actual wrapper requests:

1. NOP with six zero arguments.
2. GET_CONTEXT_ID, including successful context ID zero.
3. Echo immutable constants into a guarded nonvolatile private buffer.
4. Echo private bytes into a guarded live nonvolatile stack buffer.
5. An ordinary returning invalid-operation error.
6. Empty request with a non-NULL ignored pointer and nonempty reply capacity.
7. Both empty buffers with non-NULL ignored pointers.
8. Nonempty request with zero reply capacity, returning ENOBUFS.
9. Normal application EXIT through `orgos_exit`.

The resumed application verifies reply bytes, guards, lengths and statuses.
The trusted diagnostic checks actual captured register arguments and the
linked SVC continuation, production dispatch/completion, full saved-frame
preservation outside returning x0/x1, peer evidence and idle-root restoration.
The asymmetric sequence finishes context 0 with status -17 while context 1
still has work, then finishes context 1 with status 23. Each must report
verified 0xff before EXIT. Post-exit checks use retained records and a fixed
trusted backing oracle; controlled-copy policy for EXITED is unchanged.

This mode also exercises common memset/memcpy/memcmp as part of ordinary
buffer preparation and checking. It is not comprehensive memory-library
acceptance. USB/MIDI foreground services run between bounded syscall slices.

`terminal api [0|1]` separately exercises the public console wrappers under
the normal instance-bound terminal grant. The application emits
`EL0 console API: READY` with explicit CRLF, accepts `api!` without Enter,
and verifies statuses, counts, actual input and nonvolatile storage guards
after resumption. Before the exchange it verifies empty READ/WRITE with
ignored non-NULL pointers, full-width oversized READ/WRITE and invalid
nonempty buffers. The trusted diagnostic observes all six corresponding
IPC requests, canonical arguments, public syscall continuation and returned
statuses. No register/wire construction occurs in this API exchange.

The existing `terminal ipc` mode retains its private raw-call construction,
explicit decoding and synthetic-argument production transport checks.
Both modes share the foreground coordinator and peer checks, grant/reclaim
path and delimiter guard. They complete through the acceptance-only final
NOP; neither demonstrates normal owner EXIT. The coordinator never resumes
the sentinel BRK. Limits are 30 seconds/30,000 cooperative entries and do
not preempt nontrapping code. Runtime_test links the console API but reports
both acceptance-specific exchanges UNAVAILABLE. See the
[Pi procedure](higher-half-testing.md#public-console-api-acceptance).

Integrated `terminal acceptance` modes additionally use the public API for
framed binary traffic, actual owner EXIT -73, an established text-store
fault, live peer denial and reset/reuse. Self-verification is observed at a
NOP checkpoint before EXIT/fault; the terminal-owner death itself is then
verified from retained kernel evidence, without broadening controlled
copies. These modes share the existing coordinator. See
[integrated acceptance](terminal.md#integrated-service-acceptance). Their
physical binary/lifecycle/MIDI evidence still requires the developer-run
procedure; native substitutions do not execute real EL0 faults or EXIT.
