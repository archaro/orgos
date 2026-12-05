<!-- SPDX-License-Identifier: MIT -->
# Application-facing syscall and IPC interfaces

OrgOS applications can use typed C calls through `userspace/include/orgos/`.
These interfaces encapsulate the existing [register-level ABI](syscalls.md);
they do not add operations, endpoints, scheduling or lifecycle mechanisms.
[Reusable startup](application-startup.md) supports ordinary `int main(void)`
and completion through EXIT. Argument processing, console services and a
complete C runtime remain unimplemented.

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

Target assertions establish int32, LP64 pointer/size widths, internal and
public aggregate sizes of 16 bytes, alignment 8 and field offsets 0/8.
Instruction checks verify the actual register moves, SVC/RET, C use of x0/x1
and EXIT sign extension. The [compiler trap facility][gcc-trap] is verified
against linked instructions; its target encoding is not inferred from a
host-native trap.

[aapcs]: https://github.com/ARM-software/abi-aa/blob/main/aapcs64/aapcs64.rst
[gcc-trap]: https://gcc.gnu.org/onlinedocs/gcc/Other-Builtins.html

## Build, ownership and namespace

The runtime sources are independently implemented MIT-licensed OrgOS code,
using the existing MIT acceptance bridge as the model and documented ABI
and compiler contracts. No third-party wrapper, compiler-header source or
support archive is incorporated. New wrapper fixtures are independently
written MIT source as well.

The acceptance configuration explicitly lists `common/memory.c`,
`userspace/runtime/syscall.S`, `syscall.c` and `ipc.c` in
USER_RUNTIME_SOURCES. The build retains selected-application isolation,
`-nostdinc`, explicit owned/staged include paths, general-register-only and
strict-alignment compilation, and independent ELF linking. No kernel object,
privileged function address, library-search path or libgcc archive resolves
application calls. The existing selected-image publication contract remains.

The input validator admits the three public headers and exact runtime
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

## Verification and limits of evidence

```sh
python3 tests/runtime_test.py
```

Native fixtures compile the production wrappers against a substitute raw
bridge, checking 151 encoded calls, full-width values, zero IDs, empty
canonicalisation, signed boundaries and nonvolatile reply publication.
An isolated returning-bridge child reaches the production nonreturning trap.
The real acceptance C mode is also executed with a substitute bridge for both
IDs, including wrong-ID and corrupt-reply calibration. These are native C
results, not AArch64 exception-transition evidence.

Target checks inspect the independently linked ELF and exact bridge
instructions, public/internal layouts, wrapper call destinations, defensive
BRK, permissions, absence of dynamic/unresolved helpers and FP/SIMD use.
Disposable builds verify runtime-header dependencies and private-header
rejection. Existing raw syscall, IPC, application execution/termination,
controlled-memory and image-selection tests remain distinct coverage.

Physical wrapper execution requires the normal firmware's
[Pi acceptance procedure][runtime-pi]. It does not require a second
application installation or repeated physical-capacity fixtures. Compiler
per-function stack reports do not establish measured complete call-chain
high-water marks. Ordinary main() startup has its own focused
[acceptance](application-startup.md), separate from this wrapper mode.

[runtime-pi]: higher-half-testing.md#reusable-wrapper-acceptance

The ordinary runtime_test application exercises all supported calls and
memory functions together, with independent private state, negative main
return and explicit zero exit. Its [integrated acceptance matrix](
runtime-acceptance.md) separates linked/native checks, prior developer
hardware evidence and the expanded Pi procedure.
