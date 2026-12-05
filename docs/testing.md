# Build and validation

`Makefile` builds the kernel from `src/*.c` and `src/*.S`. The repository
contains a focused host check for the independent userspace image contract.
On-device functional diagnostics and synthetic self-tests remain available
through the [console](console.md).

## Established validation

The Cortex-A72 GNU17 target build passes without warnings. Toolchain
inspection verifies the fixed image bounds, load-segment permissions,
vector alignment, private backing reservations and absence of runtime
relocations. [Resource bounds][resources] describe the linked image.

The developer has physically validated execution-context isolation,
controlled user-memory copying, syscall dispatch and resumed EL0 IPC,
including fault containment and reset/reuse, on the Raspberry Pi 4B.
Independent external-fixture testing also establishes high-address DMA
integrity, ownership/reclamation and sustained bidirectional USB-MIDI
operation with the supported CME interfaces. These results establish the
tested behaviour on that fixture, not general hardware compatibility.

Synthetic diagnostics, source inspection and external delivery tests have
different coverage. The procedures below specify their expected outcomes
and limitations.

## Build

Run from the repository root with GNU Make and an AArch64 GNU toolchain:

```sh
make
```

The default cross-toolchain prefix is `aarch64-linux-gnu-`. Override it
when needed, for example:

```sh
make CROSS=aarch64-none-elf-
```

The compiler targets Cortex-A72, GNU17, freestanding C, a static large
code model and general registers only. The linker uses `link.ld` to
produce `obj/acceptance/kernel8.elf`; GNU objcopy converts its load
addresses into
`kernel8.img`. Python 3.9+ validates the embedded application; GNU Make
4.3+ is required.
No native C compiler is needed.

For a clean build and a checksum to identify the installed image:

```sh
make clean
make -j4
sha256sum kernel8.img
```

`make APP=acceptance` explicitly selects the default and sole permanent
application. Its trusted configuration and sources live under
`userspace/applications/acceptance/`. Kernel objects/dependencies are in
`obj/acceptance/kernel/`; application artifacts are in
`obj/acceptance/userspace/`. `obj/acceptance/kernel8.img` is compared and
atomically published to top-level `kernel8.img`, including when selecting
older cached bytes. Equal bytes preserve the published timestamp.

`make clean` removes all application build trees, obsolete flat artifacts
and the published image. `make -B kernel8.img`
forces recompilation without first removing the object directory. The
normal kernel build also builds and validates its independent application
input before generating embedding and descriptor objects.

### Independent application artifacts

```sh
make userspace
make userspace-check
python3 tests/user_image_test.py
python3 tests/embedded_image_test.py
python3 tests/application_selection_test.py
python3 tests/generic_image_test.py
python3 tests/freestanding_test.py
python3 tests/memory_test.py
python3 tests/runtime_test.py
python3 tests/startup_test.py
python3 tests/runtime_debt_test.py
python3 tests/context_admission_test.py
python3 tests/user_memory_test.py
python3 tests/application_execution_test.py
```

The explicit userspace target produces
`obj/acceptance/userspace/application.elf`,
`application.bin` and `application.json`, plus a link map and `.su` stack
reports. It requires Python 3.9 or later with only its standard library.
`make -j4 all userspace` builds both independent artifacts in parallel.
The default target embeds the checked application without executing it.

The host test uses a disposable tree. It checks incremental source/header
and layout dependencies, failure cleanup, unresolved kernel references,
unexpected allocated sections, capacity limits, malformed ELF entry/header
values, corrupted payload/metadata and clean removal. The embedding test
additionally checks kernel dependencies, embedded bytes,
derived descriptor fields, private reservations and table capacities.
The admission host test additionally requires a native C compiler (`cc`,
overridable with `HOST_CC`) and runs production admission, policy and
dispatch code with synthetic hardware/traps. Host tests do not run EL0. See
the [image contract](userspace-images.md)
for layout, ownership and
execution constraints.

Compiler warnings, C static assertions and linker assertions remain
active. These enforce implementation contracts such as the shared C/ASM
exception-frame layout, image bounds and vector alignment. Runtime
mapping, exception, ownership and hardware-state checks remain active.

## On-device validation

Install `kernel8.img` on the existing Pi boot medium, preserving its
firmware, DTB and configuration. Use the UART console at 115200 baud.

- [Kernel/Pi procedure](higher-half-testing.md): startup, higher-half
  execution, SVC/IRQ state, EL0 isolation and contexts, allocator/DMA
  diagnostics, USB hotplug and sustained foreground operation.
- [MIDI procedure](midi-testing.md): application receive verification,
  external input/output observation and target-only synthetic diagnostics.
- [Controlled user memory](user-memory.md): buffer API contract and fixed
  `usermem test` coverage; the kernel/Pi procedure includes exact commands.
- [EL0 system calls](syscalls.md): ABI, request ownership and finite
  `syscall test`; target results remain separate from a successful build.
- [IPC transport](ipc.md): bounded messages/static EL1 endpoints and
  `ipc test`; real traps establish ownership for synthetic transport checks.
- [EL0 IPC integration](ipc-integration.md): `ipc integration` checks actual
  resumed clients, independent/interleaved progress, registers and isolation.
- [Console reference](console.md): command syntax, ownership restrictions
  and the distinction between synthetic checks and physical transfers.

A successful build establishes compilation and linkage, not boot, IRQ
handling, cache coherence, DMA integrity or physical MIDI delivery.
Check actual hardware behaviour with the procedures below.

## Diagnostic coverage

These checks establish different properties; none substitutes for the
independent external MIDI fixture or a physical boot of the installed image.

| Command | Coverage when run on the Pi |
| --- | --- |
| `usermem test` | Controlled copies, rejection, isolation and cleanup |
| `syscall test` | Real EL0 calls/resumption, ABI and claim lifecycle |
| `ipc test` | Real trap setup, EL1 transport and private handler fixtures |
| `ipc integration` | Resumed client reply consumption and isolation |

Shared diagnostic helpers compare context/mapping snapshots and enforce
idle/EMPTY admission. Workload expectations and independent verification
oracles stay in their respective diagnostics.

The integration workload includes 31 operations per normal client, a
reply-derived request, independent kernel oracles and deliberately corrupted
reply calibration. It requires all six scenarios PASS, normal clients
`31/31 verified`, `failures=0`, `normal=yes`, and `328/328 steps` with zero
aggregate failures. The transport fixtures do not prove resumed client
verification; integration does not replace malformed-handler coverage.

RUNNING/active-transition rejection, fatal unowned/EL1/SError exceptions,
impossible post-validation copy failures and fatal invariant handling are
source-inspected, not dynamically injected. Compiler/linker assertions and
a clean build check compilation and linkage. See the
[consolidated Pi sequence](higher-half-testing.md#consolidated-validation)
and [measured resource bounds][resources].

[resources]: higher-half-kernel.md#image-and-diagnostic-resource-bounds

## Integrated Pi check

This procedure combines kernel, USB, MIDI and exact-address DMA checks.
Use an independent MIDI peer; synthetic results and local queue
acceptance do not establish physical delivery.

1. Cold-boot the installed image. Record its hash, `kmap`, `uptime`,
   `irq`, `usb devices`, `physmem`, `page` and `usb resources`. Require
   verified high mappings, normal enumeration and no controller/dispatch
   fault or orphan waiter. Use actual generations, not assumed increments.
   Compare resource counts in equivalent production and detached states.

2. Confirm ordinary MIDI and SysEx both ways through opened logical IN
   port 1 and OUT port 2. Inspect `midi port list` first. If IDs 1/2 are
   unused, provision them for observed generation G:

   ```text
   midi port bind 1 in G 0
   midi port bind 2 out G 0
   midi port open 1
   midi port open 2
   ```

   For existing matching definitions, use `midi port close 1` and
   `midi port close 2`, then the two open commands above. Do not overwrite
   unrelated definitions. Capture startup separately and let it finish
   before starting a new measured stream. On HORACE:

   ```sh
   amidi -l
   amidi -p hw:0,0,0 -d -a -c -r ordinary-out.bin
   ```

   With capture active, issue on OrgOS:

   ```text
   midi port write 2 bf 66 2a
   midi port sysex begin 2
   midi port sysex write 2 7d 66 2a
   midi port sysex end 2
   ```

   Require accepted commands and the complete serial stream
   `BF 66 2A F0 7D 66 2A F7`. Stop capture with Ctrl+C after drain and
   compare its whole binary content, retaining every unexpected byte:

   ```sh
   printf '\277\146\052\360\175\146\052\367' > ordinary-expected.bin
   cmp ordinary-expected.bin ordinary-out.bin
   amidi -p hw:0,0,0 -S 'BF 66 2B F0 7D 66 2B F7'
   ```

   Read port 1 until six ordered events arrive: CC `BF 66 2B`, SysEx
   BEGIN, DATA 7D, DATA 66, DATA 2B, END. Read again on EMPTY without
   resending; require no ABORT/loss. Use fresh filenames outside the
   checkout and override the RawMIDI port as needed.

3. Run `dma owner`, `dma cache`, `dma edge`, `dma usb test`; require
   synthetic PASS and balanced private allocations. These do not replace
   physical payload checks. For direct testing, run `midi auto off`,
   physically unplug and wait for verified teardown to the detached
   resource state. Reconnect with `usb auto on`, obtain fresh G and require
   IN not started, OUT idle, no downstream waiters or production owner.

4. Use an installed, available page such as `0xbffff000`, checking inventory
   and successful exact allocation. If unavailable, preserve the rejection
   and explicitly select another validated page, such as `0x10000000`;
   never accept a silent fallback. On HORACE, start a fresh unfiltered
   payload capture after startup has drained. On OrgOS:

   ```text
   dma usb out G 0xbffff000 0b bf 66 2a
   dma usb status
   ```

   Require submitted yes, COMPLETE, code 1/residual 0, timeout=no, CPU
   ownership, selected allocation/TRB MATCH and transfer/event TRB
   correlation. The high-page example must report CPU VA
   `0xffffff80bffff000`, bus/buffer `0x00000001bffff000`. The independent
   capture must contain exactly serial `BF 66 2A`. Save status before
   `dma usb retire G`; wait for reclamation AND completed lifecycle/
   fresh eligible generation H, with equivalent MIDI-off accounting.

5. Prepare HORACE's command before arming the fresh IN generation:

   ```text
   dma usb in H 0xbffff000 64
   ```

   Require matching submitted/device-owned PENDING, then immediately send
   `amidi -p hw:0,0,0 -S 'BF 66 2B'` on HORACE, within ten seconds.
   Save final `dma usb status`: require timely COMPLETE, exact CPU-owned
   `0B BF 66 2B`, received 4/residual 60/code 13, zero sentinel mismatches,
   correct selected PA/VA/bus/programmed buffer and TRB correlation.
   Retire H and wait for full teardown/reclamation and equivalent-state
   accounting. Neither timeout nor failed Stop/Disable permits release.
   On failure preserve logs and use the existing lifecycle; do not force
   memory reuse, automatically resend or rearm a diagnostic endpoint.

6. Restore `midi auto on`, obtain replacement generation R, require both
   services Running and refresh/open logical handles. Repeat step 2 to
   confirm ordinary MIDI/SysEx restoration. With no diagnostic allocation
   retained, perform the short simultaneous application-path run in
   [bidirectional traffic check](midi-testing.md#bidirectional-traffic-check).
   Require both sequences, frozen receive PASS, drained USB-confirmed
   output, zero new loss/malformed/rejection/failure counters and advancing
   uptime/interrupts with unchanged `kmap`. Compare final page/USB
   accounting with the initial equivalent production state. A persistent
   IN TD/waiter is legitimate; no orphan waiter or retained diagnostic
   page is allowed. Record actual rates and skipped/unobserved outcomes.

G/H/R are placeholders for observed decimal generations, not literal
console variables. A build or queued-message count alone is not
end-to-end hardware validation.

The [final independent C Pi procedure][c-execution]
adds real application IPC and explicit protection instructions to the
existing regression sequence. Host tests do not establish hardware results.

[c-execution]: higher-half-testing.md#independent-c-execution

## Build selection and concurrency

`make APP=acceptance profile` builds and validates only the isolated
`obj/acceptance/kernel8.img`. It leaves the top-level image untouched.
Separate different-application invocations may build `profile` concurrently;
concurrent same-application builds and simultaneous top-level publishers
are unsupported. No other permanent application name is currently allowed.

Ordinary parallel targets within one invocation remain supported, including
`make -j4 all userspace`. A failed build stops before top-level publication;
retained firmware is the previous successful result. A successful unchanged
build validates without relinking or rewriting identical publication bytes.
`userspace-check` checks existing selected products and never regenerates
missing or invalid metadata. See [application selection][app-selection]
for configuration and artifact details, and the [focused Pi check][app-pi]
for physical acceptance. Static selection switching is tested in temporary
trees and needs no disposable fixture installation on the Pi.

[app-selection]: userspace-images.md#build-time-application-selection
[app-pi]: higher-half-testing.md#application-selection-regression

## Freestanding support verification

The [freestanding interface](freestanding-support.md) describes ownership,
GNU17/AArch64 assumptions, deliberate omissions and separate memory objects.
`tests/freestanding_test.py` compiles target ABI assertions and a disposable
support-using application; it inspects complete include dependencies,
independent ELF linkage, instructions and rebuild isolation.
`tests/memory_test.py` executes renamed production common-source routines
under native address/undefined-behaviour sanitizers. Neither is physical
AArch64 execution evidence. The normal firmware's existing diagnostics
exercise the kernel memory object; userspace memory execution remains for
subsequent runtime acceptance.

## Reusable wrapper verification

`tests/runtime_test.py` executes production C wrappers with a native bridge
substitute and the actual acceptance C mode, including calibration failures.
It checks target AAPCS64 instructions and layouts, independent linkage,
public/internal header dependencies, no FP/SIMD and unchanged builds.
These static/native results are separate from actual EL0 requests observed
by `el0ctx application runtime` on the Pi. See the
[public runtime contract](application-runtime.md) and its focused procedure.

## Ordinary C startup checks

`tests/startup_test.py` checks both permanent builds, parallel isolated
profiles, cached switching/publication, standalone validation, unchanged
increments and start.S dependency isolation. It checks ordinary startup
against the eight empty logical-region combinations and six signed return
variants, and inspects the real target call sequence, all four memory
call destinations, IPC wrapper calls and C accesses. Native fixtures exercise
production C wrappers/workload/memory with 21 failure calibrations per ID,
and the bounded trusted runner with simulated transitions and production
IPC transport/echo. These checks
do not execute AArch64 on the host. See [startup contracts][startup] and
the [two-installation Pi procedure][startup-pi].

[startup]: application-startup.md
[startup-pi]: higher-half-testing.md#ordinary-c-startup-acceptance

The focused `runtime_debt_test.py` checks effective compiler/linker command
and tool-identity changes, unchanged command timestamps, selection isolation,
all executable-page snapshot mutations and claim-scoped audit boundaries.
The common native hardware fixture is `tests/context_fixture.h`; each
admission, exit, memory and startup test owns its own assertions and entry
point. Ordinary C instruction checks follow the pointer argument through
register moves, and an alternate saved-register allocation is calibrated.
