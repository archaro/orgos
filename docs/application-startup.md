<!-- SPDX-License-Identifier: MIT -->
# Ordinary C application startup

An ordinary OrgOS application defines `int main(void)`. Its trusted build
configuration selects `_start` from `userspace/runtime/start.S` as the
independently linked entry. Startup calls main with BL, calls `orgos_exit`
with its returned int, then executes BRK #0 if that call unexpectedly
returns. It never returns through the incoming LR, which admission sets
to zero. The 12-byte entry does not change SP. BL establishes main's return
address while retaining the kernel-established 16-byte stack alignment.
These call and result rules follow [AAPCS64][aapcs]; linked instructions
are separately checked by `tests/startup_test.py`.

The existing [image-aware admission](application-admission.md) owns
initialization: executable/immutable mappings, private writable and stack
backing, data-template restoration, complete private-page scrubbing, zero
BSS, deterministic registers, aligned SP and the trusted entry PC. Startup
adds no data copying, BSS clearing, stack setup or initialization descriptor.
The admission operation remains transactional.

Returning from main and explicitly calling `orgos_exit(int)` use the same
existing [EXIT service](application-termination.md). Every signed C int
is valid normal completion, including zero, positive values, negatives and
INT32_MIN/MAX. The wrapper reads the returned W0 as a signed int and
sign-extends it to the canonical 64-bit argument; unspecified upper X0 bits
are irrelevant. Nonzero application status is not a syscall error. There is
no eight-bit exit-status restriction. A returned EXIT traps in the wrapper;
startup's own BRK is a second defensive instruction, not a completion path.

The current freestanding convention supplies no argc/argv, environment,
standard streams, TLS, constructors/destructors, atexit registration,
dynamic relocation, C++ runtime, heap initialization or POSIX process
startup. There are no placeholder implementations or empty argument vectors.
The [typed runtime calls](application-runtime.md) and OrgOS-owned
[freestanding headers and memory functions](freestanding-support.md) are
available. All new startup, application and diagnostic source is independently
implemented OrgOS MIT code. No external CRT, headers or archives are linked.

[aapcs]: https://github.com/ARM-software/abi-aa/blob/main/aapcs64/aapcs64.rst

## Application selection

```sh
make APP=runtime_test
make APP=runtime_test userspace-check
make APP=acceptance
```

Acceptance remains the default and normal published firmware. Exactly one
selected application is embedded. Both configurations retain independent
kernel/userspace objects, dependency files, metadata, ELF, payload and
firmware under `obj/<application>/`. The top-level `kernel8.img` is always
the selected published image, even when switching to an older cached build.
See [build selection](userspace-images.md#build-time-application-selection)
for concurrent profile builds and publication restrictions.

`runtime_test/application.mk` explicitly lists main.c, the generic layout
marker, common/memory.c and reusable startup/syscall/IPC sources. Its entry
is `_start`; its trusted diagnostic selection is `runtime_test`. Generic
image validation is mandatory, and acceptance metadata is absent. The
selection enables only the startup aggregate; it is not inferred from
application bytes or ELF symbol names. `none` remains the generic fixture
selection without a workload-specific diagnostic contract.

The acceptance configuration retains its private assembly entry, raw
bridge, NOP/BRK completion, exact fault sites and execution/termination/
wrapper diagnostics. It does not link start.S or require main. Editing
start.S rebuilds its ordinary application consumer without relinking the
acceptance image.

## Runtime-test workload

The small deterministic main checks an initialized global of 37 and a zero
BSS global, then changes both. These two globals are volatile so real
accesses remain observable; ordinary locals and IPC buffers are not volatile.
Main calls NOP, obtains and checks its trusted context ID, then calls a
non-inlined C helper with a local structure. The helper makes another NOP
and checks globals and local state after resumption. Main checks its local
update, then calls the memory and IPC helpers before checking state again.
Context 0 returns -23 from main. Context 1 explicitly calls orgos_exit(0).
These are workload-specific expected statuses, not general success rules.

The memory helper calls the separate production memset, memcpy, memmove
and memcmp bodies. A guarded, aligned structure places its byte buffer at
an unaligned offset of three. Checks cover memset conversion of 0x1a5 to
0xa5, nonoverlapping copy, both overlapping move directions, return-pointer
identity, equal and unequal comparisons with unsigned high bytes, guards
and zero-length operations with valid pointers. This is a small actual-EL0
exercise, not a repetition of the exhaustive native suite. Calls remain
external under -fno-builtin without LTO.

The IPC helper uses immutable 16-byte constants, a guarded private writable
buffer and a guarded ordinary stack buffer. The first echo copies constants
to private data; the second copies context-specific private bytes to the
stack. Both instances use the same private VA but XOR their request bytes
with different masks, 0xa5 for context 0 and 0x5a for context 1. Resumed C
checks status, exact length, expected bytes and guards. A returning unknown
operation must produce ENOSYS and no changed bytes. A final empty echo
passes ignored non-NULL pointers; the typed wrapper transmits zero VAs and
the application verifies successful zero length and unchanged buffers.
Global and main-local state must survive all four calls. No userspace
staging or duplicate kernel validation is added.

Self-check failures return these distinct positive statuses:

| Status | Check |
| --- | --- |
| 101 | Original initialized data and zero global |
| 102 / 103 | Initial NOP / trusted caller identification |
| 104 / 105 / 106 | Helper NOP / resumed state / helper result |
| 107 / 108 | Memset conversion and return / memcpy, equality and guards |
| 109 / 110 | Backward / forward overlapping memmove |
| 111 / 112 | Unsigned unequal memcmp / zero-length memory operations |
| 113 / 114 | Constants echo status/length / bytes and guards |
| 115 / 116 | Private-to-stack echo status/length / expected private bytes |
| 117 / 118 | Returning IPC error / preserved buffers |
| 119 / 120 | Empty echo status/length / preserved buffers |
| 121 | Global and main-local state after IPC |

Such completion is normal EXIT but fails the known workload's expected
outcome. No private control record, phase globals, application-specific
assembly or mode configuration is used.

## Trusted startup aggregate

`el0ctx application startup` is available only with the trusted runtime_test
selection. It requires idle mappings and both slots EMPTY. The existing
execution-context module remains the sole lifecycle owner; the runner uses
normal application admission, resume, production syscall dispatch, read-only
info/frame observations and reset. It reuses admission's static snapshot
buffers and instance bookkeeping through application_diag_support.c. A
shared 12 KiB tail snapshot covers executable pages beyond the first,
without another service-ownership mechanism. It never writes application
memory or frames.

Each run has exactly eight expected returns from EL0: NOP, GET_CONTEXT_ID,
NOP, constants echo, private-to-stack echo, invalid-operation IPC, empty
echo, EXIT. Both slots are admitted before stepping. Context 0 first makes
one call; context 1 progresses through its seventh call while context 0 is
quiescent; context 0 completes and restarts directly from EXITED while
context 1 remains quiescent; context 0 completes again, then context 1 exits.
There are at most 24 entries across these three runs. A step bound does
not bound execution time before a trap: there is no preemption or watchdog.
USB and MIDI foreground service opportunities occur after each completed
entry/service pair.

Initial observations check trusted entry PC, zero GPRs/NZCV/LR, aligned SP,
exact template restoration, zero BSS/unused capacity and scrubbed stack.
The runner checks distinct identities, data/stack backing and roots, actual
SVC frames and arguments, caller-ID results, preserved peer frame/lifecycle/
private pages, immutable pages and idle-root restoration. Observed IPC
addresses must be in the expected constants/private/live stack regions;
returning status/length, error zero result and empty canonical arguments
are checked independently of application self-verification. It checks
APPLICATION_EXIT, exact signed status, released claim, retained frame and
rejected post-exit resumption and controlled reads. Direct restart must
have a fresh identity and cleared observations; the application rechecks
its initialization. Cleanup resets only test-owned instances and leaves
both EMPTY. Faults and unexpected operations fail the aggregate.

Expected completion lines are:

```text
  Startup context 0: EXITED status -23 (main return)
  Startup context 0: EXITED status -23 (main return)
  Startup context 1: EXITED status 0 (explicit exit)
Application startup test: PASS (... checks, 0 failures)
```

Runtime_test reports the acceptance-only execution, termination and runtime
commands UNAVAILABLE; generic image/mapping/admission diagnostics remain.
Acceptance reports startup UNAVAILABLE and retains all established tests.

## Verification and evidence

`python3 tests/startup_test.py` compiles the real application C and production
wrappers and all four production memory bodies natively with a substitute
bridge. It checks both caller paths and 21 failure calibrations per ID,
including memory, IPC bytes/guards/status/length, state and signed returns.
A separate fixture executes the production runner, lifecycle, dispatcher
and real IPC transport/echo with synthetic transitions, including fault,
unexpected-operation,
self-check-failure and peer-corruption calibration. These are not actual
AArch64 startup execution.

Target inspection checks exact startup BL/BL/BRK, main/helper/wrapper calls,
real local/global accesses, signed EXIT conversion, defensive traps, LOAD
permissions, absence of unresolved/dynamic dependencies, privileged symbols
and FP/SIMD. Disposable ordinary C variants independently link all eight
empty constants/data/BSS combinations with minimum immutable backing, zero
logical/template extents and full private capacity. Six additional return
variants check target W0 encodings for 0, 1, -1, -17 and both signed extrema,
paired with the production wrapper's SXTW instruction. They are not
additional developer firmware installations.

Actual Pi acceptance is the [two-application procedure][pi]. It executes
negative ordinary return and explicit zero exit after successful memory and
IPC checks, including a direct restart. Signed extrema retain static/native
coverage; no hardware execution of disposable variants is claimed. Evidence
is recorded in the [runtime acceptance matrix](runtime-acceptance.md).
Startup does not provide a general loader, application manager, scheduler,
console or protected services.

[pi]: higher-half-testing.md#ordinary-c-startup-acceptance

## Adding an ordinary application

A future application needs a reviewed name in SUPPORTED_APPS and a trusted
`userspace/applications/<name>/application.mk`. Use the existing explicit
source-list mechanism, for example:

```make
override USER_NAME := example
override USER_SOURCES := userspace/applications/example/main.c
override USER_ENTRY := _start
override USER_DIAGNOSTICS := none
override USER_SHARED_SOURCES := userspace/image_layout.S
override USER_RUNTIME_SOURCES := common/memory.c userspace/runtime/start.S \
  userspace/runtime/syscall.S userspace/runtime/syscall.c \
  userspace/runtime/ipc.c
```

This is a configuration example, not an installed third supported selector.
After the reviewed allowlist/configuration addition, `make APP=example`
uses independent artifacts and generic validation without workload-specific
acceptance metadata. Do not select the runtime_test diagnostic for a
workload that does not implement its known contract. Keep application
headers local or use the approved public/staged headers; no kernel-private
include path is supplied. The generic layout marker permits empty logical
constants/data/BSS without dummy globals. One static selected image is
embedded; adding a build-time application is not runtime executable loading.

A representative application using the actual public interface is:

```c
#include <orgos/syscall.h>
#include <orgos/ipc.h>
#include <string.h>

static const unsigned char message[] = {0x80, 0x01, 0xff};

int main(void) {
  unsigned char reply[sizeof(message)];
  if (orgos_nop() != SYSCALL_OK)
    return 1;
  orgos_context_result_t context = orgos_get_context_id();
  if (context.status != SYSCALL_OK)
    return 2;
  orgos_ipc_result_t result = orgos_ipc_call(IPC_ENDPOINT_ECHO, IPC_ECHO,
      message, sizeof(message), reply, sizeof(reply));
  if (result.status != SYSCALL_OK || result.length != sizeof(message) ||
      memcmp(message, reply, sizeof(message)))
    return 3;
  return 0;
}
```

Context ID zero is valid. The endpoint remains a static EL1 echo service;
this example does not provide console input/output or protected services.

## Memory and stack budget

The current Cortex-A72 optimized builds have these sizes. Logical writable
use includes initialized data, alignment gaps and BSS. Payload padding is
counted only in mapped backing and compact payload rows; private BSS, stack
and translation tables are NOLOAD.

| Measurement (bytes) | acceptance | runtime_test |
| --- | ---: | ---: |
| Reusable startup | absent | 12 |
| Application executable content | 2676 | 2868 |
| Mapped executable extent | 4096 | 4096 |
| Available logical text capacity | 13708 | 13516 |
| Immutable constants content | 16 | 16 |
| Immutable constants backing | 4096 | 4096 |
| Initialized-data template | 8 | 4 |
| Logical BSS extent | 192 | 32 |
| Total logical writable use | 200 | 40 |
| Available private writable capacity | 3896 | 4056 |
| Compact application payload | 8200 | 8196 |
| Raw firmware | 495616 | 479232 |
| Physical reservation from 0x80000 | 1638400 | 1613824 |
| Physical image end | 0x210000 | 0x20a000 |
| Headroom below protected 16 MiB maximum | 14614528 | 14639104 |

Capacities remain 16 KiB text, 4 KiB constants, 4 KiB private writable,
4 KiB private stack, 16 KiB kernel stack and five translation-table pages
per user root. The private IPC buffer is 24 bytes, with bytes starting at
an unaligned offset of three. Shared diagnostic support owns a 17392-byte
state object (including the existing two-slot private/frame snapshots) and
one 12288-byte executable-tail snapshot. The first text page and constants
reuse the active slot's original snapshot pages. Every mapped executable
page participates in byte-exact comparison; mutation calibration covers
two- and four-page images. The runner retains 48 bytes for observed buffer
addresses. These are bounded test oracles, not another lifecycle owner.
Admission, acceptance and ordinary startup live in separate modules;
shared start/initialization checks and failure labels have one implementation.

Compiler per-function stack reports are: runtime_test main 96, continued
32, memory_check 112, exchange 112 and reply_ok 0 bytes. NOP uses 32,
GET_CONTEXT_ID 48, IPC 48 and EXIT 16. The assembly entry and bridge do not
change SP. Common memory functions report zero frames. Acceptance_run uses
32 bytes, exercise 144, wrappers 112, terminate 48, multiply 16 and buffer
checking 16. The startup runner reports step 928 and aggregate 528 bytes.
The shared start helper uses 192, initial-state verification 816 and peer
comparison 512 bytes. Acceptance's largest service function uses 4688
bytes. These are compiler estimates for individual functions, not measured
complete call-chain high-water marks.
