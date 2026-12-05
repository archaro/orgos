# Kernel validation and Raspberry Pi acceptance

Earlier numeric image addresses below are historical artifact measurements.
For the expanded normal image and isolated placement fixtures, use the
[current capacity procedure](protected-image.md#raspberry-pi-acceptance) and
its image manifest. Compare all addresses with the installed image.

## Diagnostic procedure

Use a Pi 4B, a supported USB-MIDI adapter/peer and the UART console at
115200 baud. Diagnostic addresses depend on the linked image; compare
address relationships and printed translations. The sections below
describe the commands and expected outcomes.

## Build and cold boot

```sh
make clean
make -j4
sha256sum kernel8.img
```

Require a successful build without compiler warnings. Install the
built `kernel8.img` using your usual SD-card procedure without replacing
firmware, DTB or configuration. Cold power-cycle the Pi. Require normal
startup, relocated FDT, physical inventory, allocator and the line:

```text
Initialising MMU... OK (high kernel; user-only TTBR0).
```

Require the existing PCIe/VL805/xHCI/internal-hub initialization and
`Console ready.`. A console after a reported USB startup failure is not
acceptance of preserved USB functionality.

Require a `Kernel memory:` summary before `Console ready.`. Code used plus
data used must equal total linked use, which must not exceed the image
reservation. Total allocated must equal image reservation plus runtime
allocated; the latter is a multiple of 4096 bytes. Compare the image
reservation with the OrgOS kernel range in `physmem`, and runtime allocation
with `page` only at equivalent device states: foreground enumeration can
allocate more pages after the boot snapshot.

## Consolidated validation

After the cold boot above, inspect existing state with `el0ctx status`.
Both contexts must be EMPTY before destructive diagnostics. Do not reset a
retained workload just to make a test run; inspect its result and explicitly
finish or discard it first. Run the core sequence:

```text
kmap
kmap test
svc
el0
usermem test
el0ctx status
syscall test
el0ctx status
ipc test
el0ctx status
ipc integration
el0ctx status
kmap
svc
el0
```

Require verified high mappings and idle TTBR0, kernel and serial EL0 PASS,
and each memory/syscall/transport aggregate PASS with zero failures. All
status queries after cleanup must show both contexts EMPTY. For integration
require exactly these scenario outcomes:

```text
IPC integration independent: PASS
IPC integration interleaved: PASS
IPC integration asymmetric: PASS
IPC integration fault context 0/reuse: PASS
IPC integration fault context 1/reuse: PASS
IPC integration verifier calibration: PASS
```

Normal-client summaries must show `31/31 verified`, `failures=0`,
`normal=yes`. The register/state, reply/error/guard, peer isolation and idle
summary must PASS. Require aggregate `IPC integration test: PASS` with
`328/328 steps` and zero failures. Deliberate fault/calibration clients have
specific negative outcomes checked by the harness; they are not normal
clients and must not be counted as successful normal termination.

Run the core sequence twice without reboot to check repeatability. Then
complete the detailed [independent/interleaved context procedure][contexts],
including fault/cross/alias variants, and
[admission/stack exclusion](#admission-and-stack-exclusion). Exercise retained
READY, YIELDED, EXITED and FAULTED refusal using the focused procedures
below. Internal lifecycle tests cover pending SYSCALL refusal. Malformed
commands must not mutate state. Explicitly
reset test-owned contexts after inspecting retained outcomes. Pending claim
and completion checks are internal to `syscall test` and `ipc test`; no
arbitrary console syscall injection interface exists.

Finish with both contexts EMPTY and `kmap` showing the original idle TTBR0,
unchanged TTBR1 and verified high mappings. Repeat `svc` and `el0` and
require PASS. No service claim may survive diagnostic cleanup; the checked
lifecycle assertions must pass.

Run actual external MIDI delivery before, between and after diagnostics
using the [integrated Pi check](testing.md#integrated-pi-check), including
ordinary CC/SysEx both ways, concurrent application traffic, DMA ownership
and hotplug. Also complete
[USB-MIDI alongside contexts](#usb-midi-alongside-context-diagnostics) and
[memory, hardware and sustained service][sustained],
including ten minutes of traffic, responsive console, IRQ observations and
three cold boots. Observe actual generations and logical port state;
preserve unrelated port definitions and separate startup traffic. Compare
page/resource counts only in equivalent states using the installed image's
reserved
page count. A legitimate armed production IN waiter is not an orphan.

[contexts]: #independent-contexts-and-return-continuations
[sustained]: #memory-hardware-and-sustained-service

Compilation and source inspection do not establish physical behaviour.
Validate the installed image with the applicable on-device and external
fixture checks. A missing IRQ observation is not PASS.

## Kernel instructions, pointers, stack and vectors

Run these at the prompt:

```text
help
kmap
kmap test
svc
irq
uptime
```

Expected:

- `kmap`: `Higher-half kernel: ACTIVE / VERIFIED` and
  `Privileged TTBR0 identity mappings: NONE (verified)`.
- Observed kernel C PC, ordinary foreground PC, current EL1 SP, stack
  base/top and VBAR are high, starting `0xFFFFFF80`. Each reported
  hardware PA equals VA minus `0xFFFFFF8000000000`. The current SP lies
  within the reserved 16 KiB stack. TTBRs are physical page addresses;
  TTBR0 is the empty idle root, distinct from TTBR1.
- `kmap test` prints
  `High kernel execution/stack test: PASS`, calculation result 42
  (expected 42), and three high C PCs/stacks with correct PAs.
  It exercises ordinary nested high C calls on the permanent high stack.
- `svc`: `EL1 SVC context test: PASS (x0-x30, SP, NZCV, DAIF)`.
  It also prints `High vector/handler: VERIFIED`, actual vector/C handler
  PCs and handler SP/SP-16 with their hardware physical backing.
- IRQ counts increase with fresh UART activity, overruns stay zero,
  uptime advances and the prompt continues to work.

To observe a real IRQ, type commands separately after each prompt:

```text
irq arm
uptime
irq
```

Require `IRQ observation ARMED.`, then `EL1h IRQ: PASS`, high vector,
handler and interrupted kernel PCs, high handler SP, correct handler
and stack/interrupted PAs, and `Handler/EOI completed: YES`. Repeat this
arm/query sequence five times with fresh UART input and USB/MIDI traffic.
`NOT OBSERVED` means another actual interrupt must be observed; it is
never a passing result. `FAIL` or `IRQ regime: INVALID` fails acceptance.

For EL0 IRQ observation, arm while MIDI input is arriving, run repeated
`el0` diagnostics or bounded context resumptions, then inspect the IRQ
record. An observed EL0 IRQ must report PASS, a low user interrupted PC,
a high vector/C handler/stack and completed EOI. Its interrupted PA is
checked against the recorded owned user root, because the idle root no
longer maps user code. The program is short, so EL0 IRQ observation may
remain `NOT OBSERVED`; record that case as outstanding timing evidence,
not as PASS and not as a reason to alter fault/interrupt policy.

## MMU audit timing

Use public validity-audit profiling around a bounded diagnostic:

```text
kmap audit start
ipc integration
kmap audit stop
kmap audit status
```

Require the ordinary integration PASS and EMPTY-context results. Start
clears counters and reports MEASURING; stop reports STOPPED. Calls must be
nonzero, failures zero, and repeated status after stop must preserve the
counts and timings. `kmap audit start extra` and `kmap audit invalid` must
print usage without changing profiling state. Finish with `kmap` and `svc`.

The timer measures full public validity checks while interrupts are masked,
including counter-read cost but excluding lock/unlock. Root-switch audits
are not counted. Integration also invokes diagnostic validity checks, so
these command-wide figures are not isolated IPC latency or end-to-end
throughput. Microsecond resolution can report zero for short samples.
All mapping audits execute whether timing is enabled or disabled. Use Pi
measurements to assess cost before changing validation frequency.

## Serial EL0 isolation

Run `el0` twice. Each run must print `EL0 execution test: PASS`, result
42, dedicated mappings OK, SVC round trip OK, expected privileged-register
fault, stack read OK, both intact canaries and zero mismatch masks.
The three memory fault results must be:

| Test | Result (verified) | ESR_EL1 |
| --- | --- | --- |
| Kernel data read | Exact TRANSLATION FAULT | `0x92000006/07` |
| EL0 code write | PERMISSION FAULT | `0x9200004F` |
| EL0 stack execute | PERMISSION FAULT | `0x8200000F` |

FAR is the printed kernel canary PA, code canary VA and `0x800000000`,
respectively.

The kernel-data read produces a translation fault because TTBR0 does not
map that physical address. Exact site/status/FAR validation
still gates recovery. Follow both runs with `kmap` and `svc`;
require the same valid high regime and empty idle lower root.

## Controlled user memory

After the cold-boot kernel and serial EL0 checks above, run:

```text
el0ctx reset 0
el0ctx reset 1
kmap
usermem test
el0ctx status
kmap
svc
usermem test
el0ctx status
kmap
svc
```

Require `User-memory test: PASS` with zero failures on both runs. The
diagnostic covers both context IDs in READY/YIELDED, exact full pages,
first/last bytes, unaligned partial copies and surrounding guards. Its
negative cases check range/argument rejection, preserved destinations,
both backing pages, lifecycle and saved frames/faults, inactive lifecycle
states and reset/reuse. See [the coverage contract](user-memory.md).
Each run must leave both contexts EMPTY, the original empty idle TTBR0
selected, unchanged TTBR1 and high mappings verified, with `svc` passing.

The printed `RUNNING/active-transition rejection: source-inspected only`
is an explicit coverage limitation, not a dynamic test PASS. Foreground
commands cannot safely run inside that synchronous transition, and there
is no exception-handler test hook. Review the owner admission guard for
global transition rejection, including the peer, and READY/YIELDED/SYSCALL
admission. Review the copy path for no translation-register writes; the
synthetic register snapshots additionally check before/after equality.

Check destructive-test refusal while context 0 is READY and YIELDED:

```text
el0ctx start 0
el0ctx status
usermem test
el0ctx status
el0ctx resume 0
el0ctx status
usermem test
el0ctx status
el0ctx resume 0
el0ctx resume 0
el0ctx resume 0
el0ctx resume 0
el0ctx resume 0
usermem test
el0ctx status
el0ctx reset 0
el0ctx start 0 fault
el0ctx resume 0
el0ctx resume 0
el0ctx status
usermem test
el0ctx status
el0ctx reset 0
usermem test
```

Every call with a non-EMPTY slot must print the both-contexts-EMPTY refusal
and preserve results, counters, raw fault and peer state. The intact
normal payload must still finish with result 42 and cooperative PASS;
the fault variant must still report containment PASS. The EXITED slot
also refuses the destructive test. After explicit reset, the final test
must PASS. Repeat this refusal sequence with IDs exchanged to check peer
ownership admission. Use `kmap` after rejections to require idle TTBR0.
`usermem`, `usermem test extra` and `usermem invalid` must print usage
without mutation. No arbitrary address or copy operands are accepted.

Continue with the individual, interleaved, fault/cross/alias and stack
exclusion procedures below. Reset both contexts afterwards, then run
`el0`, `svc` and `kmap`; require their existing PASS/verified results and
idle TTBR0. Finish with the USB-MIDI procedure below, including ordinary
CC and SysEx delivery in both directions, no new loss, responsive console
and equivalent-state page/resource accounting. The user-memory diagnostic
allocates no
pages; its scratch storage is reserved in the kernel image. Build success
alone establishes none of these on-device or independent delivery results.

## EL0 system calls

After cold boot, the kernel/serial EL0 checks and controlled user-memory
checks above, require both context slots EMPTY, then run:

```text
kmap
syscall test
el0ctx status
kmap
svc
usermem test
syscall test
el0ctx status
kmap
svc
el0
```

Each system-call run must print:

```text
System-call independent: PASS
System-call interleaved: PASS
System-call lifecycle: PASS
System-call faults: PASS
System-call test: PASS (... checks, 0 failures)
```

The actual count replaces `...`. Each run includes both callers making
21 successive real EL0 calls independently, then another 21 each with
alternating entries. No manual stepping inside `syscall test` is required.
Require no individual `syscall FAIL` lines. The calls cover NOP and
GET_CONTEXT_ID, unknown/full-width operation numbers, every invalid argument
position, attempted peer identity and subsequent valid calls. Snapshots
verify the results actually observed on re-entry, all preserved GPRs,
SP_EL0 and NZCV; saved frames check the full expected PSTATE and following
instruction PC. Entry/trap root, kernel register checks and idle-root
restoration must pass at every step. Lifecycle tests include two pending
callers, completion ownership, duplicate/unclaimed completion, pre-service
resume rejection and reset/reuse. Fault tests include unsupported and
unapproved legacy SVC sites plus an unexpected BRK, with a usable peer.

The final status must show both contexts EMPTY; `kmap` must show the same
idle TTBR0/TTBR1 and verified high regime. `svc`, `el0` and
`usermem test` must report their existing PASS results. RUNNING/active
guards and fatal unowned/EL1/SError paths are explicitly source-inspected
only; the test does not provoke them or install an exception hook.

Verify refusal to discard a live context or retained result:

```text
el0ctx start 0
syscall test
el0ctx status 0
el0ctx resume 0
syscall test
el0ctx status 0
el0ctx resume 0
el0ctx resume 0
el0ctx resume 0
el0ctx resume 0
el0ctx resume 0
syscall test
el0ctx status 0
el0ctx reset 0
el0ctx start 0 fault
el0ctx resume 0
el0ctx resume 0
syscall test
el0ctx status 0
el0ctx reset 0
syscall test
```

READY, YIELDED, EXITED and FAULTED must each cause the both-contexts-EMPTY
refusal without changing state, counters, results, raw fault or the peer.
The intact calculation must finish with five yields, result 42 and PASS;
the fault variant must still report containment PASS. The final run after
explicit reset must PASS. Repeat with IDs exchanged. `syscall`,
`syscall invalid` and `syscall test extra` must print usage with no mutation.
No arbitrary operation/register/completion operands are accepted.

Then perform the individual and interleaved calculation, fault/cross/alias,
stack exclusion and USB-MIDI procedures below. Include `syscall test` and
`usermem test` between physical CC/SysEx traffic checks, with both contexts
reset explicitly when their results are no longer needed. Require exact
independent peer delivery in both directions, no new losses, responsive
console/time/IRQ progress and equivalent-state page/USB resource counts.
Use the installed image's reserved-page count when comparing accounting.
Synthetic target PASS does not establish
physical delivery. See [ABI and coverage](syscalls.md) for inspected limits.

## IPC transport

After cold boot and the kernel, serial EL0, user-memory and system-call
checks above, run with both context slots EMPTY:

```text
kmap
ipc test
el0ctx status
kmap
svc
ipc test
syscall test
usermem test
el0ctx status
kmap
svc
el0
```

Require `IPC transport test: PASS` with zero failures on both runs, and no
individual `ipc FAIL` assertions. Each case uses a real EL0 SVC to establish
ownership, then tests production transport in EL1. Both callers also use
the actual syscall-to-echo route. The printed limitation is deliberate:
the client does not re-enter EL0 to observe reply data. This is focused
synthetic transport testing, not comprehensive client ABI integration.

The cases cover exact/max/empty/overlapping/unaligned payloads, distinct
caller data at identical VAs, both invalid buffer extents, full advertised
reply capacity, identifier/size truncation, reply guards/confidentiality,
claim ownership and reset/reuse. Dispatch counters and private fixtures
verify pre-dispatch rejection, denied authority, malformed results and
endpoint errors after staging writes. Fixtures are absent from the EL0
endpoint namespace. The test observes invariant rejection without taking
the fatal production-wrapper path; it does not claim kernel panic recovery.
RUNNING/active transitions and impossible post-validation copy failures
are source-inspected only. See [IPC contracts](ipc.md).

Every run must leave both slots EMPTY, no service claim and the original
idle TTBR0 selected. `kmap` must retain verified high mappings and TTBR1;
`svc`, `el0`, `syscall test` and `usermem test` must still PASS.

Check refusal without discarding an existing workload:

```text
el0ctx start 0
ipc test
el0ctx status 0
el0ctx resume 0
ipc test
el0ctx status 0
el0ctx resume 0
el0ctx resume 0
el0ctx resume 0
el0ctx resume 0
el0ctx resume 0
ipc test
el0ctx status 0
el0ctx reset 0
el0ctx start 0 fault
el0ctx resume 0
el0ctx resume 0
ipc test
el0ctx status 0
el0ctx reset 0
ipc test
```

READY, YIELDED, EXITED and FAULTED must each cause the both-contexts-EMPTY
refusal, preserving counters, result, raw fault and peer. The calculation
must still finish with five yields, result 42 and cooperative PASS; the
fault variant must still report containment PASS. The final IPC run after
explicit reset must PASS. Repeat with IDs exchanged. `ipc`, `ipc invalid`
and `ipc test extra` must print usage without mutation. No arbitrary
endpoint, address, claiming or completion command is offered.

Continue with all individual/interleaved calculation, fault/cross/alias,
stack-exclusion and USB-MIDI checks below. Include `ipc test` between
physical CC/SysEx traffic checks with contexts explicitly reset when their
results are no longer needed. Require independent delivery both ways, no
new losses, advancing uptime/IRQ counters, responsive console and unchanged
equivalent-state page/USB accounting. Use the installed image's reserved-page
count. Target synthetic PASS alone does not establish physical delivery.

## EL0 IPC integration

After cold boot, perform the MMU, kernel, serial EL0 and transport checks
above, then run with both context slots EMPTY:

```text
kmap
kmap test
svc
el0
ipc test
ipc integration
el0ctx status
kmap
svc
ipc integration
ipc test
syscall test
usermem test
el0ctx status
kmap
svc
el0
```

Both integration runs must report each of these scenarios PASS:

```text
IPC integration independent: PASS
IPC integration interleaved: PASS
IPC integration asymmetric: PASS
IPC integration fault context 0/reuse: PASS
IPC integration fault context 1/reuse: PASS
IPC integration verifier calibration: PASS
```

Normal client summaries require `31/31 verified`, `failures=0`,
`normal=yes`. The aggregate must be `IPC integration test: PASS` with
`328/328 steps` and zero failures. The register/state, reply/error/guard,
peer-isolation and idle checks must also PASS. No individual
`IPC integration FAIL` assertion is acceptable.

These checks execute the client comparisons at resumed EL0: generated and
reply-derived requests, actual status/length/reply consumption, full arena
guards, non-result registers, SP and NZCV. C independently verifies those
records, actual bytes, saved PSTATE, roots and exact following-SVC PC.
Every entry compares the inactive peer's complete backing/frame/lifecycle.
Fault scenarios exchange roles: an owned BRK after two verified replies
retains its fault while the peer communicates, then the slot is reset and
reused for a fresh complete workload. The calibration intentionally damages
one test-owned reply byte; PASS requires the client to detect it and take
its failure exit. That expected rejection must not be confused with an
ordinary client failing or an IPC error changing reply memory.

Require both contexts EMPTY afterwards, no stale claim, the original idle
TTBR0 and unchanged TTBR1/pinned regime under `kmap`. All diagnostics in
the sequence must PASS. Source/build audits alone
cannot establish these actual EL0 outcomes. See
[client layout, bounds and coverage](ipc-integration.md).

Check refusal to discard retained state:

```text
el0ctx start 0
ipc integration
el0ctx status 0
el0ctx resume 0
ipc integration
el0ctx status 0
el0ctx resume 0
el0ctx resume 0
el0ctx resume 0
el0ctx resume 0
el0ctx resume 0
ipc integration
el0ctx status 0
el0ctx reset 0
el0ctx start 0 fault
el0ctx resume 0
el0ctx resume 0
ipc integration
el0ctx status 0
el0ctx reset 0
ipc integration
```

READY, YIELDED, EXITED and FAULTED must each produce the both-slots-EMPTY
refusal while preserving results, counters, fault records and peer state.
The normal calculation must finish with five yields, result 42 and PASS;
the fault variant must report containment PASS. Repeat with IDs exchanged.
`ipc integration extra` and `ipc integration 0` must print usage without
mutation. The SYSCALL-state refusal follows the same non-EMPTY guard and
is source-inspected; no arbitrary pending-request console control is added.

Continue with all individual/interleaved context, fault/cross/alias and
stack-exclusion procedures below. Keep physical CC and SysEx traffic working
both ways between diagnostics; run `ipc integration` only after explicitly
resetting contexts whose results are no longer needed. Require independent
peer delivery, responsive console, advancing uptime/IRQ counters, no new
MIDI losses and equivalent-state page/USB accounting. Use the installed image's
reserved-page count. Actual EL0 IPC verification and physical USB-MIDI
delivery are separate acceptance results.

## Independent contexts and return continuations

For each ID (0, then 1), run this sequence with the peer EMPTY:

```text
el0ctx reset 0
el0ctx reset 1
el0ctx start ID
el0ctx resume ID
el0ctx resume ID
el0ctx resume ID
el0ctx resume ID
el0ctx resume ID
el0ctx resume ID
el0ctx status ID
svc
kmap
```

ID is a placeholder for the decimal context ID. Require READY, five
YIELDED results 7/14/21/28/35, then EXITED/result 42, six resumptions,
five yields, zero mismatch masks and cooperative PASS. `kmap` must show
the empty idle TTBR0 root and verified high mappings after every return;
`svc` must pass. Repeat with interleaved contexts:

```text
el0ctx reset 0
el0ctx reset 1
el0ctx start 0
el0ctx start 1
el0ctx resume 0
el0ctx resume 1
el0ctx status
```

Start reports READY. Both roots and physical stack backings differ;
both stack VAs are `0x800000000`. First resume reports YIELDED, result 7,
resumptions 1, yields 1, valid RW/XN mappings with aliases denied,
address switching OK and zero context/kernel mismatch masks.

Repeat the alternating pair of resume commands five more times. Each
context yields results 14, 21, 28, 35, then exits with 42 on its sixth
resumption, five yields, stack contents OK and
`EL0 cooperative test: PASS`. Interleave physical MIDI input/output and
`uptime` between resumptions. After each pair, `kmap` must report the
same TTBR1, high PC/SP/VBAR and empty idle TTBR0. `svc` must still pass.

For each ID and each variant `fault`, `cross`, `alias`, run this pattern
(substitute the ID and variant; keep its peer running normally):

```text
el0ctx reset 0
el0ctx reset 1
el0ctx start 1
el0ctx start 0 fault
el0ctx resume 1
el0ctx resume 0
el0ctx resume 0
el0ctx status 0
el0ctx resume 0
el0ctx reset 0
```

First resume yields result 7. Second reports FAULTED, raw EC `0x24`,
the exact layout-derived ESR (`0x92000007` in the diagnostic code block,
`0x92000006` outside it), exact diagnostic PC, meaningful FAR matching the
kernel canary, peer PA or own PA respectively, correct address switching
and the relevant containment/cross-stack/physical-alias test PASS.
The faulting context cannot resume; reset reports EMPTY. Complete the
peer with 42 and zero mismatch masks, then repeat with IDs exchanged.
No fault may produce an ordinary kernel panic or resume at its bad PC.

After each FAULTED check, attempt `el0ctx start ID` before reset: it must
reject without changing the raw fault, result or peer. Reset that ID,
start its normal workload and complete all six resumptions successfully.
This checks reset/reuse rather than merely clearing the display.

Reset both contexts, run `el0`, `svc` and `kmap` again.

## Admission and stack exclusion

With both contexts reset, `el0ctx resume 0` must reject EMPTY. Start
context 0 and attempt another start: READY must reject without mutation.
Resume once and try start again: YIELDED must also reject. While context
0 is READY/YIELDED, `el0` must print:

```text
EL0 stack is owned by el0ctx; exit or reset it first.
```

Repeat the exclusion while context 0 is FAULTED. Preserve its fault record
across the rejected serial call. After reset, `el0` must pass. With only
context 1 READY or YIELDED, serial `el0` must pass and leave context 1's
state/counters unchanged; finish context 1 with 42 afterwards. An EXITED
context must reject resume, permit a fresh start and no longer exclude
the serial diagnostic from context 0's stack.

Try invalid IDs and syntax; each must reject without changing either slot:

```text
el0ctx start 2
el0ctx resume 2
el0ctx reset 2
el0ctx status 2
el0ctx start -1
el0ctx start 0 invalid
el0ctx resume 0 extra
```

Bare `el0ctx`/`el0ctx status` must report both slots; omitted IDs on
mutation commands select context 0. Inspect `kmap` after rejected calls
and contained faults: TTBR0 must be the idle root, not a user root.
Foreground commands cannot run during the synchronous switch; transition
re-entry remains guarded internally rather than being an interrupt test.

## USB-MIDI alongside context diagnostics

Keep the production MIDI services running while performing independent
and interleaved context resumptions. Between slices, exercise ordinary
CC and SysEx in both directions using the
[MIDI procedure](midi-testing.md) or [integrated Pi check](testing.md).
Require continued console/uptime/IRQ progress, exact external payloads,
no new input/output loss and healthy `usb resources`/`usb transfers G`
for the actual generation. An armed production IN waiter is legitimate.
USB/MIDI foreground service progresses between resume commands, not
inside the bounded EL0 slice. Finish with both contexts reset, serial
`el0` and `svc` passing, verified idle TTBR0 and normal MIDI operation.

## Memory, hardware and sustained service

```text
memory
fdt
fdt memory
fdt dma
physmem
cache
page
page test
page runtest
pci
pci dma
usb state
usb devices
usb topology detail
usb hubirq
irq
uptime
```

Require consistent physical RAM/reservations, relocated FDT and cache
configuration, all page/run integrity/release/accounting checks passing,
PCIe link/BAR/aperture unchanged. Page tests restore their initial free
count. CPU pointers are high; PA and PCIe bus outputs retain their
physical/device meanings.

Use the existing [MIDI physical procedure](midi-testing.md) to send and
receive real messages in both directions. Verify delivery at the peer,
not merely queue acceptance. Keep MIDI flowing while repeating the
kernel/EL0 tests. Unplug/replug the supported USB-MIDI adapter, require
its normal retirement and re-enumeration under `usb devices`/topology,
then reopen the established MIDI path and repeat bidirectional traffic.
Old handles must not attach to the replacement generation.

Run normal foreground USB/MIDI service for at least ten minutes, with
periodic `kmap`, `irq`, `uptime`, `el0`, page and resource checks.
Require responsive console, advancing time/counters, no overruns, panic,
corrupt data, stuck ownership or changed high mappings. Repeat the cold
boot and core acceptance sequence at least three times.

Record observed PASS/FAIL and any unobserved EL0 IRQ separately.

## Embedded application mappings

This procedure checks embedded storage and the extended diagnostic roots.
It does not admit or execute the independent application. Hardware steps
below have to run on the Pi; a successful host build is not their result.

1. Build with `make clean` then `make -j4 all userspace`. Run
   `make userspace-check`, record `sha256sum kernel8.img`, install that image
   and cold boot. Require normal USB startup and `Console ready.`. The
   memory report must reconcile code/data, reservation overhead and runtime
   allocations. Application subsets are 1152 code bytes, 16 constant bytes,
   8 template bytes, 8192 immutable backing bytes, 8192 private data bytes
   and the unchanged 8192 total private stack bytes for this workload.
   The descriptor is 192 bytes. Historical image measurements ended at
   `0x1fd000`, with 12288 bytes below the former 2 MiB limit. Compare
   the installed image's actual reservation with `physmem`.

2. With both contexts EMPTY immediately after boot, run:

   ```text
   el0ctx status
   kmap
   kmap test
   el0ctx status
   kmap
   svc
   el0
   ```

   Require the established high kernel execution/stack PASS and the new
   `Application mappings context 0: PASS`, context 1 PASS,
   `Application backing/admission test: PASS` and aggregate
   `Application mapping test: PASS` with zero failures. The pre-test backing
   report must show zero for both contexts on this cold-boot run. Both slots
   must finish EMPTY and `kmap` must verify idle TTBR0 and permanent TTBR1.
   The printed VA/PA ranges must agree with the current linked image.

   These new checks exercise descriptor permissions and hardware EL0
   read/write translations at both ends of every mapped page; write denial
   must be a permission fault. Guard, separation, unused text capacity,
   template and physical aliases must produce translation faults, with no
   requirement that they all stop at L3. PXN/UXN are inspected, not exercised
   through application instruction fetch. Backing tests deliberately dirty
   only unowned/test-owned pages, reject application entry without mutation,
   verify diagnostic/reset reuse, and run the existing serial `el0` workload
   with a suspended peer to check owner-only clearing.

3. Check both normal contexts together:

   ```text
   el0ctx start 0
   el0ctx start 1
   el0ctx resume 0
   el0ctx resume 1
   ```

   Repeat that pair of resume commands five more times. Require each normal
   workload to exit with result 42 after five yields, zero mismatches and
   cooperative PASS. Run `kmap` and `svc`, then `el0ctx reset 0` and
   `el0ctx reset 1`. For each of `fault`, `cross` and `alias`, run the
   following first with ID 0 and peer 1, then with ID 1 and peer 0:

   ```text
   el0ctx start PEER
   el0ctx start ID VARIANT
   el0ctx resume ID
   el0ctx resume ID
   el0ctx status ID
   el0ctx resume ID
   el0ctx start ID
   ```

   Substitute the actual numeric IDs and variant word. Require the existing
   contained-fault PASS, FAULTED state and rejection of resume/start before
   reset. Resume PEER six times and require its normal result 42/PASS.
   Reset both slots after every case. These are established lifecycle
   expectations, not execution of the new application.

4. With both slots EMPTY, run the established regression sequence:

   ```text
   usermem test
   syscall test
   ipc test
   ipc integration
   el0ctx status
   kmap test
   kmap
   svc
   el0
   ```

   Require each aggregate PASS and cleanup to EMPTY. User-memory tests retain
   diagnostic stack-only restrictions and also
   exercise application constants, private data and stack copies.
   IPC integration must retain all six scenario PASS results, normal
   clients `31/31 verified`, `failures=0`, and `328/328 steps` with zero
   aggregate failures. The copy-policy extension does not change syscall/IPC
   validation order, capacities or error precedence.

5. Check `usb devices`, `usb resources`, `uptime`, `irq`, `page` and `kmap`
   between diagnostic runs. Require advancing time/interrupts, continued
   enumeration/servicing and no retained diagnostic allocations. Open the
   observed logical MIDI ports using the existing
   [bidirectional procedure](testing.md#integrated-pi-check). With its
   independent peer capturing, issue `midi port write 2 bf 66 2a` and the
   documented SysEx sequence; require the exact external bytes. Send
   `BF 66 2B` plus SysEx from the peer and drain `midi port read 1`, requiring
   the documented ordered events without loss. Use actual port bindings and
   device generations. Queue acceptance alone is not physical delivery.

These translation probes do not establish application instruction fetch or
template restoration. The admission procedure below covers initial NOP
execution and template restoration. The independent C procedure below covers
actual application stores,
fetch protection and resumed execution.

## Application admission and NOP execution

Build and cold boot a fresh image as above, with the current payload still
8200 bytes. Confirm the boot report and `physmem` reservation agree with
the linked image. The default application mode retains the original NOP
behaviour; the extended execution mode changes its executable content. Kernel
code
and diagnostic storage determine its current physical backing; use current
printed addresses, not an older image's PAs.
Historical code/data totals were 310008 and 1228828 bytes, linked use
is 1538836 bytes, reservation is 1560576 bytes and overhead is 21740 bytes.
A historical image ended at `0x1fd000`, with 12288 bytes below its old
2 MiB limit. Use the current image observations for acceptance.

With both contexts EMPTY, run:

```text
kmap
kmap test
svc
el0
el0ctx application test 0
el0ctx status
kmap
el0ctx application test 1
el0ctx status
kmap
```

Require the established mapping/serial/SVC PASS results, then
`Application admission context 0: PASS` and context 1 PASS, each with zero
failures. Both slots must be EMPTY after each command. TTBR1 must stay
unchanged and TTBR0 must return to the empty idle root.

Each new command automatically checks initial registers, trusted entry,
private template/BSS/stack, root/backing identity, peer isolation, invalid
IDs, diagnostic-API application-PC rejection, owned and FAULTED rejection,
service-claim exclusion, no mutation on rejection, instance allocation,
reset/restart, diagnostic/application reuse, workload-specific copies and
serial
ownership. It executes the selected C application to its real NOP trap,
inspects a claimed request, and separately exercises production NOP dispatch
through `syscall_resume()`. Each successful smoke path explicitly resets
after suspension without entering the sentinel BRK. This is not application
exit; comprehensive execution uses the separate command below.

Legacy SVC identity checks printed by this diagnostic are synthetic
classification tests; they do not execute a cross-region branch. The host
admission fixture additionally covers synthetic invalid mappings/image
validity, corrupted ownership, counter exhaustion and transition guards.
Those host results are not hardware execution evidence.

To verify refusal without discarding an unrelated workload:

```text
el0ctx start 0
el0ctx application test 1
el0ctx status 0
```

Require refusal because both slots are not EMPTY, with context 0 still
READY and unmodified. Resume context 0 six times, require normal result
42/PASS, then explicitly `el0ctx reset 0`. Repeat the existing normal and
`fault`, `cross`, `alias` lifecycle sequence for each context ID using the
procedure above. Use the current peer/own backing PAs from status for FAR
expectations; both variants must retain fault containment and peer progress.

With both slots EMPTY, run:

```text
usermem test
syscall test
ipc test
ipc integration
el0ctx status
kmap test
kmap
svc
el0
usb devices
usb resources
page
uptime
irq
```

Require existing aggregate PASS results, zero failures, clean EMPTY slots,
verified high mappings and idle TTBR0. Check continued USB/MIDI foreground
servicing, no orphan waiters/controller faults and equivalent-state page
accounting. Perform the bidirectional CC/SysEx raw-MIDI test described in
[the integrated Pi check](testing.md#integrated-pi-check), using actual
bindings/generation and an independent peer. Local queue acceptance alone
is not external delivery.

### IRQ observations during application diagnostics

Use asynchronous UART or supported USB-MIDI activity. On OrgOS:

```text
irq arm
el0ctx application test 0
irq
```

Repeat with context 1 while the independent MIDI peer sends a small burst
of known CC messages. For example, send `BF 66 2B` through the already
validated raw-MIDI port during the commands. Repeat `irq arm` and the smoke
test when a fresh sample is needed. Keep normal USB/MIDI foreground service
running; do not add a busy-loop workload or change the application payload.

Require observed IRQ samples to report PASS, correct selected TTBR0,
unchanged TTBR1/high handler/stack and completed dispatch/EOI. Inspect the
printed interrupted PC: only a PC inside actual application text establishes
that the application IRQ path was exercised. A diagnostic-page PC validates
that region instead. The application interval is short, so EL0 NOT OBSERVED
is an unobserved check, not a failed sample. Record this limitation rather
than claiming application IRQ hardware coverage. Samples remain verifiable
after test cleanup because verification uses recorded root/PC and immutable
mapping facts, not the reset slot's current workload.

Pi acceptance for this image is pending until these commands are executed;
build and synthetic-host results cannot substitute for them.

## Application controlled copies and IPC buffers

Cold boot the freshly built image using the embedded-mapping installation
steps above. Record the image hash, boot memory report, `physmem`, `page`,
`usb devices` and `usb resources`. Both slots must initially be EMPTY.
The application payload remains 8200 bytes; the kernel reservation ends at
`0x1fd000` in the historical image, leaving 12288 bytes below its former
2 MiB limit; use current observations for the installed image.

Run this ordered sequence on the Pi:

```text
el0ctx status
kmap
kmap test
svc
el0
el0ctx application test 0
el0ctx status
kmap
el0ctx application test 1
el0ctx status
kmap
usermem test
el0ctx status
kmap
ipc test
el0ctx status
kmap
syscall test
ipc integration
el0ctx status
kmap
usb devices
usb resources
page
uptime
irq
```

Require every aggregate PASS with zero failures. Both admission commands
must retain their 82-check PASS results. After every aggregate, both slots
must be EMPTY and `kmap` must verify idle TTBR0, unchanged TTBR1 and no
privileged identity mappings. The cold-boot mapping check requires zero
initial backing; later retained nonzero bytes after reset are permitted.
Compare page/resource counts in equivalent USB states, not against old
image addresses or different device inventories.

No new command is needed for the additional buffers. `usermem test`
automatically exercises both application slots in READY, SYSCALL with a
real NOP claim, and YIELDED states. It checks actual constants, full private
data/BSS and stack capacity, bytes and guards, first/last/exact-end ranges,
constant padding/text/alias rejection, all-or-nothing failures, distinct
private backing, peer preservation and application/diagnostic reuse.
A fresh pristine instance is intentionally resumed into the existing
sentinel BRK to verify FAULTED copy rejection; this is a contained negative
case, separate from the admission smoke paths that reset before the BRK.
Existing diagnostic workloads must still pass their stack-only cases.

`ipc test` includes 42 additional application-buffer/diagnostic-restriction
cases across both IDs (193 total transport cases for this payload). Require
zero failures, correct staged overlapping data replies, no publication on
endpoint error and no dispatch for invalid request/full reply-capacity
ranges. This includes a capacity that crosses the private page end even
though the prospective one-byte reply would fit. Both private pages,
stacks, frames and lifecycle must remain unchanged on rejection.

These transport cases establish a genuine application NOP syscall claim
and supply synthetic IPC arguments from EL1 to the existing internal
transport. They do not execute an application IPC syscall or resume the
application to consume a reply. `ipc integration` retains actual EL0
IPC_CALL execution by diagnostic clients: all six scenarios must PASS,
normal clients must report `31/31 verified`, and the aggregate must report
`328/328 steps` with zero failures. Build or native-fixture success does
not establish any of these Pi outcomes.

Next run the normal two-context and `fault`, `cross`, `alias` sequences in
[embedded application mappings](#embedded-application-mappings), for both
faulting IDs. Require result 42/five yields for the surviving peer,
contained FAULTED results, refusal of faulted start/resume and zero
mismatches. After recording each owned result, clean up explicitly:

```text
el0ctx reset 0
el0ctx reset 1
el0ctx status
kmap
```

Do not discard unrelated suspended work to run a test. Aggregates refuse
non-EMPTY slots; finish or explicitly reset your own workloads first.

Keep foreground USB/MIDI service running between tests. Repeat `uptime`,
`irq`, `usb devices`, `usb resources`, `page` and `kmap`; require responsive
console, advancing time/counters, no controller/dispatch fault or orphan
waiters and stable allocations in equivalent states. Repeat the
[raw-MIDI bidirectional CC/SysEx procedure](testing.md#integrated-pi-check)
using observed generation and port bindings. On the independent Linux peer
use `amidi`, which does not require `/dev/snd/seq`. Capture and drain any
older traffic separately. Require Pi-to-peer bytes
`BF 66 2A F0 7D 66 2A F7`, then send
`BF 66 2B F0 7D 66 2B F7` back and verify ordered CC/SysEx events through
`midi port read 1` (substitute the actual input port). Queue acceptance
alone is not physical delivery. Repeat the established ten-minute service
and cold-boot checks above; record unobserved IRQ samples as unobserved.

Hardware acceptance of these additional copy/transport cases remains
pending until this procedure has been executed on the physical Pi.

## Independent C execution

Build with `make clean` and `make -j4 all userspace`, run
`make userspace-check`, record `sha256sum kernel8.img`, install that image
and cold boot. Require normal USB startup and `Console ready.`. Record the
boot memory report, `physmem`, `page` and resource census. The historical reservation
ended at `0x1fd000`, with 12288 bytes of headroom under the old limit. Application content is
1152 text bytes, 16 constants, 8 initialised data and 152 BSS bytes; rounded
immutable backing remains 8192 bytes and payload 8200 bytes. Both slots
must initially be EMPTY. Retained nonzero backing after later resets is
permitted; the first cold-boot mapping test must observe zero backing.

Run on the Pi:

```text
el0ctx status
physmem
page
usb devices
usb resources
kmap
kmap test
svc
el0
el0ctx application test 0
el0ctx application test 1
el0ctx status
kmap
el0ctx application execution
el0ctx status
kmap
usermem test
syscall test
ipc test
ipc integration
el0ctx status
kmap
svc
el0
usb devices
usb resources
page
uptime
irq
```

Require every aggregate PASS with zero failures, both mapping-context PASS
markers and both existing 82-check admission PASS results. The execution
command must report distinct PASS phases for C calculation, persistent
state, asymmetric isolation, genuine IPC, reply consumption, rejected IPC,
successful restart and each protection mode. Its fault records are
intentional: stores, XN fetches, guard and peer-alias loads, and a legacy
SVC must fault at the documented PC/category, with peer progress and clean
restart. A sentinel BRK cannot satisfy a store/load protection test.
No mandatory phase may be skipped. Require final
`Application execution test: PASS` with zero failures, EMPTY slots and
verified idle TTBR0/permanent TTBR1. This does not implement normal exit.

`usermem test` retains application/diagnostic copy and reuse coverage.
`ipc test` retains genuine-claim synthetic transport tests, including full
advertised capacity rejecting dispatch. `ipc integration` retains actual
diagnostic-client IPC: all six scenarios PASS, `31/31 verified` normal
clients and `328/328 steps`. These remain distinct from the independent
C execution command's actual application-originated IPC and resumed C reply
checks. Mapping translation observations are distinct from its actual
faulting instructions.

Repeat the existing normal and `fault`, `cross`, `alias` lifecycle sequence
in [embedded mappings](#embedded-application-mappings), with each ID as
faulting owner and the other as surviving peer. Normal peers must finish
42 after five yields, with zero mismatches. Faulted start/resume must be
rejected until explicit reset. The aggregate copy/admission tests already
exercise workload reuse and template restoration; do not duplicate their
full rejection matrices manually.

Do not discard unrelated suspended contexts to run an aggregate. Finish or
explicitly reset only your own workloads. After retaining the results:

```text
el0ctx reset 0
el0ctx reset 1
el0ctx status
kmap
```

For IRQ observation, arrange asynchronous UART or supported USB-MIDI input:

```text
irq arm
el0ctx application execution
irq
```

Require valid observed samples and a PC inside actual application text to
claim application IRQ coverage. Short slices may produce NOT OBSERVED;
record that limitation and repeat with fresh asynchronous traffic. Do not
interpret a diagnostic-page PC as an application sample.

The command services USB/MIDI between bounded application slices. Check
advancing uptime/interrupts, responsive console, stable equivalent-state
page/resource counts and no orphan waiters or controller/dispatch fault.
Repeat the established ten-minute foreground service and cold-boot checks.
Use the [integrated raw-MIDI procedure](testing.md#integrated-pi-check) with
observed device generation and logical port bindings. On the independent
Linux peer, use `amidi`; no sequencer device is required. Drain older
traffic separately. Require Pi-to-peer CC/SysEx bytes
`BF 66 2A F0 7D 66 2A F7`, then peer-to-Pi
`BF 66 2B F0 7D 66 2B F7`, verifying ordered input events and no loss.
Local queue acceptance does not establish physical delivery.

Record build/static, native mocks, on-device transport, hardware
translation, actual C execution/IPC, actual protection faults, observed IRQ
and physical MIDI results separately. Final H2.9.1 closure remains pending
successful developer-executed acceptance of the relevant procedure.
Reusable startup and wrappers have separate procedures below. An EL0
console service remains unimplemented.

## Normal application termination

Build and record the installed image:

```sh
make clean
make -j4 all userspace
make userspace-check
sha256sum kernel8.img
```

Cold boot the Pi using the existing installation procedure. Require normal
USB initialization and `Console ready.`. Record the boot memory report;
compare the actual reservation end with the build measurement, below the
supported `0x01000000` limit. Do not discard unrelated retained workloads.
Both slots must be EMPTY before aggregates.

```text
physmem
page
usb devices
usb resources
el0ctx status
kmap
kmap test
svc
el0
el0ctx application termination
el0ctx status
kmap
el0ctx application test 0
el0ctx application test 1
el0ctx application execution
usermem test
syscall test
ipc test
ipc integration
el0ctx status
kmap
svc
el0
```

Require `Application termination test: PASS` with zero failures and status
lines for both IDs with 0, 1, -1, 2147483647 and -2147483648. The aggregate
checks actual application rejection/resumption/exit, diagnostic EACCES
precedence, asymmetric peer progress, exact frame/status retention,
resumption/copy rejection, direct restart, initialized memory, serial
backing reuse and legacy/fault distinction. No unexpected-return phase or
contained fault may substitute for successful application exit. It resets
only its test-owned instances. Repeat the aggregate to check reuse.

Require both existing admission PASS markers, application execution PASS
with every protection phase, user-memory and syscall PASS, IPC transport
PASS and all six IPC integration scenarios PASS (`31/31 verified` normal
clients, `328/328 steps`). Require EMPTY slots after aggregates and verified
idle TTBR0/permanent higher-half mappings. Numeric check totals may grow;
zero failures and complete mandatory phases remain required.

Exercise legacy calculation and all contained negative variants:

```text
el0ctx start 0
el0ctx start 1
el0ctx resume 0
el0ctx resume 1
el0ctx resume 0
el0ctx resume 1
el0ctx resume 0
el0ctx resume 1
el0ctx resume 0
el0ctx resume 1
el0ctx resume 0
el0ctx resume 1
el0ctx resume 0
el0ctx resume 1
el0ctx status
el0ctx reset 0
el0ctx reset 1
el0ctx start 0 fault
el0ctx start 1 fault
el0ctx resume 0
el0ctx resume 1
el0ctx resume 0
el0ctx resume 1
el0ctx status
el0ctx reset 0
el0ctx reset 1
el0ctx start 0 cross
el0ctx start 1 cross
el0ctx resume 0
el0ctx resume 1
el0ctx resume 0
el0ctx resume 1
el0ctx status
el0ctx reset 0
el0ctx reset 1
el0ctx start 0 alias
el0ctx start 1 alias
el0ctx resume 0
el0ctx resume 1
el0ctx resume 0
el0ctx resume 1
el0ctx status
el0ctx reset 0
el0ctx reset 1
kmap
uptime
irq
usb devices
usb resources
page
```

Normal contexts must show legacy completion, result 42, five yields and
cooperative PASS. Each negative must be FAULTED with its protection PASS
and raw fault, never an application exit status. The established
[independent/interleaved procedure](#independent-contexts-and-return-continuations)
also exercises each faulting ID with a surviving normal peer.

Arrange asynchronous UART or supported USB-MIDI input, then run:

```text
irq arm
el0ctx application termination
irq
```

Only a valid sample with interrupted PC inside actual application text
establishes application IRQ observation. NOT OBSERVED remains unobserved.
Require responsive console, advancing uptime, stable equivalent-state
page/resource counts and no orphan waiters or dispatch/controller fault.
Keep the established ten-minute service and repeated cold-boot checks.

Use the [bidirectional raw-MIDI procedure](testing.md#integrated-pi-check)
with the observed device generation and logical ports, before and after
the diagnostics. On an independent peer use `amidi`; drain older/startup
traffic separately. Require physical Pi-to-peer bytes
`BF 66 2A F0 7D 66 2A F7`, then send `BF 66 2B F0 7D 66 2B F7` back and
verify ordered CC/SysEx events with `midi port read 1` (substitute the actual
input port). Local queue acceptance is not delivery evidence.

Build/static, native simulation, actual target execution/protection,
observed IRQ and physical MIDI results must be recorded separately.
Termination hardware acceptance is pending execution on the physical Pi.

## Generic image validation regression

Use the normal acceptance `kernel8.img`. The full empty-region matrix and
minimal generic image are disposable host build/native fixtures:

```sh
python3 tests/generic_image_test.py
```

Those fixtures link a generic kernel and use production descriptor,
admission and controlled-copy code with simulated hardware. They do not
establish actual EL0 execution. No additional persistent firmware variant
or generic-image Pi run is required by this change: user mappings, table
counts, bootstrap and transition mechanisms are unchanged. The preceding
physical-capacity fixtures do not need repetition.

For the normal firmware, cold boot and record the boot code/data, actual
reservation and application memory report. Require USB initialization and
`Console ready.`. Run this focused sequence with both contexts initially
EMPTY; aggregate commands own and clean their test instances:

```text
physmem
page
usb devices
usb resources
el0ctx status
kmap
kmap test
el0ctx application test 0
el0ctx application test 1
el0ctx application execution
el0ctx application termination
usermem test
ipc test
ipc integration
syscall test
el0ctx status
kmap
irq
usb devices
usb resources
page
```

Require both application mapping PASS markers, backing/admission PASS,
full mapping PASS, both admission PASS markers, execution PASS with every
protection phase, termination PASS with all existing status cases,
user-memory PASS, IPC transport PASS, all six integration scenarios PASS
(normal clients `31/31 verified`, `328/328 steps`) and syscall PASS.
There must be zero failures and no UNAVAILABLE/generic-only substitution
in this normal acceptance build. Finish with both slots EMPTY, verified
empty idle TTBR0 and valid permanent higher-half mappings. Match the actual
physical reservation against this build's ELF; the maximum remains 16 MiB.

Check that the console and USB/MIDI foreground services remain responsive,
with stable page/resource counts and no orphan waiters or controller faults.
Use the existing [bidirectional MIDI smoke procedure](
testing.md#integrated-pi-check) with observed device generation and ports.
Drain prior traffic, observe Pi-to-peer bytes
`BF 66 2A F0 7D 66 2A F7`, send `BF 66 2B F0 7D 66 2B F7` back and verify
ordered CC/SysEx with `midi port read 1` (substitute the actual port).
Queue acceptance alone does not establish physical delivery.

Record static validation, native simulation and developer Pi results
separately. This procedure does not assert hardware acceptance has occurred.

## Application selection regression

Build the normal acceptance firmware and record its identity:

```sh
make clean
make -j4 APP=acceptance all userspace
make APP=acceptance userspace-check
cmp kernel8.img obj/acceptance/kernel8.img
sha256sum kernel8.img
```

Install top-level `kernel8.img` using the existing procedure and cold boot.
Require `Embedded application: acceptance`, normal USB initialization and
`Console ready.`. Record the memory report and compare actual physical
reservation with `obj/acceptance/kernel8.elf`. Run with both slots EMPTY:

```text
physmem
usb devices
usb resources
el0ctx status
kmap
el0ctx application execution
el0ctx application termination
usermem test
ipc integration
el0ctx status
kmap
page
```

Require verified mappings, complete application execution and termination
PASS, user-memory PASS and all six IPC integration scenarios PASS, with no
unavailable or generic-only substitutions. Finish with both slots EMPTY,
empty idle TTBR0 and valid permanent higher-half mappings. Require responsive
console/USB foreground service, stable page/resource observations and no
controller fault or orphan waiter.

Perform the existing [bidirectional MIDI smoke check][selection-midi]
using observed device generation and logical ports.
With ports already opened, capture on the independent peer and send:

```text
midi port write 2 bf 66 2a
midi port sysex begin 2
midi port sysex write 2 7d 66 2a
midi port sysex end 2
```

Require peer bytes `BF 66 2A F0 7D 66 2A F7`; send
`BF 66 2B F0 7D 66 2B F7` back and verify ordered CC/SysEx with
`midi port read 1`. Substitute actual ports and drain previous traffic.
Local queue acceptance alone does not establish delivery.

No disposable second-application installation or repeated physical-capacity
fixture procedure is required. Those build-selection properties are tested
automatically; execution, mapping and protection mechanisms are unchanged.
Record developer hardware results separately from static/native validation.

[selection-midi]: testing.md#integrated-pi-check

## Freestanding memory support regression

Use only the normal acceptance image:

```sh
make clean
make -j4 all userspace
make userspace-check
cmp kernel8.img obj/acceptance/kernel8.img
sha256sum kernel8.img
```

Cold boot the installed image. Require `Embedded application: acceptance`,
normal USB initialization, the expected memory report and `Console ready.`.
With both contexts EMPTY, run:

```text
kmap
el0ctx application execution
usermem test
ipc test
ipc integration
el0ctx status
kmap
page
usb devices
usb resources
```

Require verified mappings, complete application execution PASS, user-memory
PASS, IPC transport PASS and all six integration scenarios PASS. Require
zero failures and no unavailable/generic-only substitutions. Finish with
both contexts EMPTY, empty idle TTBR0 and valid permanent higher-half
mappings. These commands exercise substantial kernel memory-copy/fill use.

Keep the console and USB/MIDI foreground service responsive, with stable
page/resource observations and no controller fault or orphan waiter.
Use the [existing bidirectional MIDI smoke check][memory-midi] with observed
ports. With opened OUT port 2, capture on the peer and send:

```text
midi port write 2 bf 66 2a
midi port sysex begin 2
midi port sysex write 2 7d 66 2a
midi port sysex end 2
```

Require peer bytes `BF 66 2A F0 7D 66 2A F7`. Send
`BF 66 2B F0 7D 66 2B F7` back, then use `midi port read 1` to verify the
ordered CC/SysEx events. Substitute actual ports and drain older traffic.
Queue acceptance is not physical delivery evidence.

Do not repeat physical-capacity fixture installations or install a new
generic image solely for compile-time header checks. The ordinary acceptance
workload does not call its newly linked userspace memory routines; their
actual AArch64 application execution remains for subsequent runtime
acceptance. Record developer hardware results separately from target
compilation, static linkage and native memory semantics.

[memory-midi]: testing.md#integrated-pi-check

## Reusable wrapper acceptance

Build and install only the normal acceptance firmware:

```sh
make clean
make -j4 all userspace
make userspace-check
cmp kernel8.img obj/acceptance/kernel8.img
sha256sum kernel8.img
```

Cold boot. Require `Embedded application: acceptance`, normal USB startup,
the expected memory report and `Console ready.`. Begin with EMPTY contexts:

```text
el0ctx status
kmap
el0ctx application runtime
el0ctx application execution
el0ctx application termination
syscall test
ipc test
ipc integration
el0ctx status
kmap
page
usb devices
usb resources
```

Require `Application runtime test: PASS` with zero failures and these
observations:

```text
Runtime context 0: EXITED status -17, verified 0xff
Runtime context 1: EXITED status 23, verified 0xff
```

The aggregate checks actual application NOP/context-ID calls (including
successful ID zero), immutable/private/stack IPC, application-side ordinary
reply verification, empty-pointer canonicalisation, returning errors and
normal signed EXIT. An unexpected-return BRK or FAULTED state cannot
substitute for EXITED. The two instances progress asymmetrically and preserve
the inactive peer. Cleanup resets only test-owned instances.

Require the established full application execution, raw termination,
syscall, IPC transport and six integration PASS results, with no unavailable
or generic-only substitution. Finish with both slots EMPTY, verified empty
idle TTBR0 and permanent higher-half mappings. Check responsive foreground
USB/MIDI service, stable page/resource observations and no controller fault
or orphan waiter.

Use the [existing bidirectional MIDI smoke check][wrapper-midi] with observed
ports. With opened OUT port 2, capture on the peer and send:

```text
midi port write 2 bf 66 2a
midi port sysex begin 2
midi port sysex write 2 7d 66 2a
midi port sysex end 2
```

Require peer bytes `BF 66 2A F0 7D 66 2A F7`. Send
`BF 66 2B F0 7D 66 2B F7` back and verify ordered events with
`midi port read 1`. Substitute actual ports and drain older traffic.
Local queue acceptance is not physical delivery evidence.

No second application installation or physical-capacity fixture repetition
is required. Static/native wrapper checks do not establish these actual
AArch64 transitions. Record developer hardware results separately. Ordinary
main() startup has its own two-application procedure below.

[wrapper-midi]: testing.md#integrated-pi-check

## Ordinary C startup acceptance

Use only the two permanent firmware selections for integrated runtime
acceptance. No additional hardware is required by the memory/IPC extension:
use the existing Pi and supported bidirectional USB-MIDI fixture/peer. Do
not install disposable return-status or physical-capacity fixtures.

Build and publish runtime_test:

```sh
make -j4 APP=runtime_test all userspace
make APP=runtime_test userspace-check
sha256sum kernel8.img obj/runtime_test/kernel8.img
```

Copy the published `kernel8.img` to the Pi boot partition and cold boot.
Require `Embedded application: runtime_test`, normal higher-half/USB startup
and `Console ready.`. With ordinary incoming MIDI traffic where available,
run this ordered sequence at the OrgOS prompt:

```text
el0ctx status
kmap
kmap test
el0ctx application test 0
el0ctx application test 1
irq arm
el0ctx application startup
irq
el0ctx application execution
el0ctx application termination
el0ctx application runtime
el0ctx status
kmap
page
usb devices
usb resources
```

Require generic mapping/admission PASS with zero failures, retaining their
explicit generic/acceptance-UNAVAILABLE qualifications. Startup must report
`Application startup test: PASS` with zero failures, two context-0
`EXITED status -23 (main return)` lines and one context-1
`EXITED status 0 (explicit exit)` line. Only these expected completions
establish successful application self-verification; any positive failure
status or contained fault fails the aggregate.

Linked call inspection plus successful application checks supplies evidence
for the actual four memory routines and ordinary IPC. The two contexts use
the same private buffer VA with different expected contents. Each run makes
eight calls: NOP, GET_CONTEXT_ID, NOP, two echoes, invalid-operation IPC,
empty echo, EXIT. The second context-0 run verifies direct restart, restored
data/BSS and repeated memory/IPC checks with fresh identity. The runner
checks post-exit rejection, independent roots/backing, peer preservation,
returning results and idle-root restoration without writing app state.

An observed `EL0 IRQ: PASS` must show an interrupted PC in the ordinary
application's actual text, high vector/handler/stack, the correct owned root
and `Handler/EOI completed: YES`. A sample from mapping/admission diagnostics
is not evidence of interruption of the ordinary application; arming directly
before startup isolates this observation. EL1h PASS alone does not establish
an EL0 sample. If EL0 is NOT OBSERVED, record missing timing evidence;
optionally repeat arm/startup/query under existing incoming traffic. Do not
report absent IRQ evidence as PASS or add a spinning workload to force it.
Keep previously established IRQ coverage separate.

Final contexts must be EMPTY and kmap must show the idle lower root.
Acceptance execution/termination/runtime must each report UNAVAILABLE.
Page/USB reports must remain healthy; the bounded runner pumps foreground
USB/MIDI between entries. The 24-entry total limit bounds returns from EL0,
not CPU time before a trap or preemption.

Switch back and publish acceptance:

```sh
make -j4 APP=acceptance all userspace
make APP=acceptance userspace-check
sha256sum kernel8.img obj/acceptance/kernel8.img
```

The hashes must match the selected cached/rebuilt firmware. Copy the newly
published image to the Pi and cold boot. Require
`Embedded application: acceptance` and normal boot/USB startup. Run:

```text
el0ctx status
el0ctx application execution
el0ctx application termination
el0ctx application runtime
el0ctx application startup
syscall test
usermem test
ipc test
ipc integration
el0ctx status
kmap
page
usb devices
usb resources
midi port list
```

Require the existing application/syscall/copy/IPC aggregates PASS with zero
failures, startup UNAVAILABLE, final EMPTY slots and idle root. Perform the
existing [bidirectional MIDI smoke check](testing.md#integrated-pi-check)
using the actual current ports and draining old traffic: send ordinary
CC/SysEx from Pi to peer, verify the complete peer bytes, send CC/SysEx back
and verify ordered application events without loss/ABORT. Queue acceptance
alone is not physical delivery evidence. No repeat of every individual
protection negative or temporary physical-capacity installation is required.
Leave acceptance as the published normal firmware.

Record actual hardware results in the [runtime acceptance matrix](
runtime-acceptance.md) separately from static/native results. The preceding
startup package's zero main return and explicit negative exit were already
developer-confirmed. This procedure adds negative ordinary main return and
explicit zero exit after integrated memory/IPC verification. Signed extrema
retain static/native coverage without a claimed Pi result. The developer has confirmed successful execution of this final procedure
and runtime closure. Keep using it for subsequent regression checks; no
individual ordinary-C IRQ sample is implied. Closure does not start
console work.
