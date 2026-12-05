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
accesses remain observable; ordinary locals are not volatile. Main calls
NOP, obtains and checks its trusted context ID, then calls a non-inlined
C helper with a local structure. The helper makes another NOP and checks
globals and local state after resumption. Main checks the helper's local
update before completion. Context 0 returns zero from main. Context 1
explicitly calls orgos_exit(-17).

Self-check failures return distinct positive statuses: 101 initialization,
102 first NOP, 103 caller identification, 104 helper NOP, 105 resumed
state, and 106 helper result. Such completion is normal EXIT but fails the
known workload's trusted diagnostic expectations. No private control record,
phase globals, application-specific assembly or mode configuration is used.

## Trusted startup aggregate

`el0ctx application startup` is available only with the trusted runtime_test
selection. It requires idle mappings and both slots EMPTY. The existing
execution-context module remains the sole lifecycle owner; the runner uses
normal application admission, resume, production syscall dispatch, read-only
info/frame observations and reset. It reuses admission's static snapshot
buffers and instance bookkeeping, without additional page storage or a
service-ownership mechanism. It never writes application memory or frames.

Each run has exactly four expected returns from EL0: NOP, GET_CONTEXT_ID,
NOP, EXIT. Both slots are admitted before stepping. Context 0 first makes
one call; context 1 progresses through its third call while context 0 is
quiescent; context 0 completes and restarts directly from EXITED while
context 1 remains quiescent; context 0 completes again, then context 1 exits.
There are at most twelve entries across these three runs. A step bound does
not bound execution time before a trap: there is no preemption or watchdog.
USB and MIDI foreground service opportunities occur after each completed
entry/service pair.

Initial observations check trusted entry PC, zero GPRs/NZCV/LR, aligned SP,
exact template restoration, zero BSS/unused capacity and scrubbed stack.
The runner checks distinct identities, data/stack backing and roots, actual
SVC frames and arguments, caller-ID results, preserved peer frame/lifecycle/
private pages, immutable pages and idle-root restoration. It checks
APPLICATION_EXIT, exact signed status, released claim, retained frame and
rejected post-exit resumption and controlled reads. Direct restart must
have a fresh identity and cleared observations; the application rechecks
its initialization. Cleanup resets only test-owned instances and leaves
both EMPTY. Faults and unexpected operations fail the aggregate.

Expected completion lines are:

```text
  Startup context 0: EXITED status 0 (main return)
  Startup context 0: EXITED status 0 (main return)
  Startup context 1: EXITED status -17 (explicit exit)
Application startup test: PASS (... checks, 0 failures)
```

Runtime_test reports the acceptance-only execution, termination and runtime
commands UNAVAILABLE; generic image/mapping/admission diagnostics remain.
Acceptance reports startup UNAVAILABLE and retains all established tests.

## Verification and evidence

`python3 tests/startup_test.py` compiles the real application C and production
wrappers natively with a substitute bridge. It checks both caller paths,
failure calibration and returned signed values including both extrema. A
separate fixture executes the production runner, lifecycle and dispatcher
with synthetic transitions, including fault, unexpected-operation,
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

Actual Pi acceptance is the [two-application procedure][pi]. The permanent
workload executes ordinary zero return and explicit negative exit on the Pi
when that procedure is performed. Negative ordinary return and signed
extrema are covered by static/native checks; no hardware execution of those
disposable variants is claimed. Comprehensive runtime closure remains
separate. Startup does not provide a general loader, application manager,
scheduler, console or protected services.

[pi]: higher-half-testing.md#ordinary-c-startup-acceptance

## Memory and stack budget

The current Cortex-A72 optimized builds have these logical sizes. Payload
padding is included only in the compact payload row; private BSS, stack
and table storage are NOLOAD.

| Measurement (bytes) | acceptance | runtime_test |
| --- | ---: | ---: |
| Reusable startup | absent | 12 |
| Application executable content | 2676 | 884 |
| Immutable constants content | 16 | 0 |
| Initialized-data template | 8 | 4 |
| Logical BSS extent | 192 | 4 |
| Compact application payload | 8200 | 8196 |
| Raw firmware | 499712 | 479232 |
| Physical reservation from 0x80000 | 1630208 | 1601536 |
| Physical image end | 0x20e000 | 0x207000 |
| Headroom below protected 16 MiB maximum | 14622720 | 14651392 |

Both applications map one 4 KiB text page and one constants page, with the
latter minimum backing present even for zero logical constants. Capacities
remain 16 KiB text, 4 KiB constants, 4 KiB private writable, 4 KiB private
stack, 16 KiB kernel stack and five translation-table pages per user root.
No new page snapshot storage is added. The runtime_test startup-specific
kernel functions occupy 2788 executable bytes: admit 300, step 1552 and
aggregate 936. Acceptance includes only the unavailable stub; shared command
and stub additions increase its aggregate code accounting by 192 bytes.

Compiler per-function stack reports are: runtime_test main 64, continued
32, NOP 32, GET_CONTEXT_ID 48, EXIT 16 and IPC 48 bytes. The assembly entry
and bridge do not change SP. Common memory functions report zero frames.
Acceptance_run retains 32 bytes, exercise 144, wrappers 112,
terminate 48, multiply 16 and buffer checking 16. The startup runner reports
admit 208, step 928 and aggregate 528 bytes. Shared helpers include initial
state verification 832 and peer comparison 512. Existing acceptance's
largest service function remains 4720 bytes. These are compiler estimates
for individual functions, not measured complete call-chain high-water marks.
