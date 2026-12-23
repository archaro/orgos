# Building and running OrgOS

Run GNU Make from the repository root. The AArch64 toolchain prefix is
`aarch64-linux-gnu-`; override `CROSS` for another installation. Python 3.9
or later and GNU Make 4.3 or later are required for image validation and
artifact generation.

```sh
make -j4
make userspace-check
```

The default is `APP=console FIRMWARE=production`: boot automatically starts
context 0 with explicit trusted grants. `APP=diagnostic` selects the ordinary
C example without automatic admission. Validate both:

```sh
make APP=diagnostic
make APP=diagnostic userspace-check
make APP=console
make APP=console userspace-check
```

Paths below use `diagnostic`; console products use `obj/console/` instead.
Switching back to a cached selection republishes the selected bytes, even if
that image is older. Each selection embeds exactly one independent application.

## Development isolation checks

`FIRMWARE=development` uses `obj/development/APP/` and supports a trusted
`DIAG` selection. Production rejects diagnostic parameters. Neither image
has an interactive diagnostic command interpreter. The temporary recovery
editor is linked but enabled only by deliberate `FIRMWARE=development
DIAG=none RECOVERY=on`. See the catalogue for all parameters, contexts,
ownership and phased physical procedures.

```sh
python3 tools/development_test.py
make APP=diagnostic FIRMWARE=production profile
make APP=console FIRMWARE=production profile
make APP=diagnostic FIRMWARE=development DIAG=ipc profile
make APP=console FIRMWARE=development DIAG=none profile
python3 tools/development_isolation_test.py
```

Model checks cannot establish physical results or preserve a measured MIDI
rate by assertion. Repeat production MIDI acceptance on the Pi. The fixed
`foreground-profile` procedure permits comparison without restoring an EL1
runtime profiling command. Retired invocation forms and replacements are
listed in the catalogue.

## Build products

Kernel objects and firmware live in `obj/diagnostic/kernel/` and
`obj/diagnostic/kernel8.img`. Application objects, ELF, payload and layout
metadata live in `obj/diagnostic/userspace/`. The selected firmware is
compared and atomically published to `kernel8.img`.

`make userspace` builds and validates the independent application.
`make userspace-check` checks existing products without repairing missing
or invalid files. The checker enforces LOAD permissions, fixed capacities,
entry placement, dependency boundaries and explicit object inputs. It
rejects unresolved/dynamic dependencies and unapproved headers or sources.
Compiler warnings, C layout assertions and linker bounds remain enabled.

Effective commands and tool identities are tracked under
`obj/diagnostic/commands/`. Changed commands rebuild their consumers;
identical command records preserve timestamps. Dependency files track
headers. `make profile` builds the selected firmware without publishing
`kernel8.img`. Concurrent builds of the same selection or concurrent
publishers are unsupported.

`make clean` removes generated objects and firmware. It does not alter
sources or boot configuration. Failed builds do not publish replacement
firmware. Build and image checks do not establish physical device behavior.

## Raspberry Pi operation

Copy `kernel8.img` to the Pi boot partition and cold boot. Require normal
higher-half kernel and USB startup, `Embedded application: console` and the
protected `OrgOS EL0 console` banner and immediate prompt; no extra Enter or EL1 launch is needed. Use 115200 baud, eight data bits, no
parity, one stop bit and no flow control on the UART terminal.

The [console reference](console.md) describes the temporary EL1 recovery
operations and ordinary EL0 commands. Development tests use the
[fixed procedure catalogue](development-diagnostics.md). Build one selected
procedure on the host, copy its image and cold boot; it runs without a UART
test command. Every `DIAG=...` invocation below denotes a separate trusted
build and boot, never an EL0/EL1 command or an automatic test suite. Return
to production firmware for ordinary application acceptance. Preserve each
procedure's output and ownership/cleanup evidence before another boot.

For explicit manual inspection only, build
`make APP=diagnostic FIRMWARE=development DIAG=none RECOVERY=on`, then
inspect the ordinary application one bounded entry at a time:

```text
el0ctx application start 0
el0ctx resume 0
el0ctx resume 0
el0ctx resume 0
el0ctx resume 0
```

The four entries perform NOP, GET_CONTEXT_ID, echo IPC and EXIT. Expect
EXITED with application status 0. Inspect the retained state before
`el0ctx reset 0`. A fault requires explicit reset before another admission.
Each resume returns to the ordinary foreground loop; there is no scheduler
or preemption of application code that never traps.

## Interactive console

Build `make` and copy `kernel8.img` to the Pi. Disable local echo. The EL0
banner and prompt appear automatically; use the local commands directly.
`exit`, Ctrl-D and `restart` complete the current instance. After native
cleanup and terminal reclamation, a fresh instance starts automatically.
Each new banner leads directly to the prompt. `supervisor status` and
`supervisor previous` report current policy and retained signed outcomes.
No normal operation or failure opens the EL1 editor.

Manual launch/stepping examples elsewhere in this guide require explicit
`FIRMWARE=development DIAG=none RECOVERY=on`. They are development
mechanism tests, not normal production operation. Named `DIAG` selections
run in their own declared environments without a manual launch. The
[automatic acceptance sequence](#automatic-console-acceptance) covers the
production operating environment; the [supervisor
contract](console-supervisor.md) defines authority, timeout and replacement
semantics.

## Shared presentation and argument checks

The focused standalone host check uses the actual shared formatter,
application argument helpers and command dispatcher. Stub service calls
only establish invocation/formatting behavior; they do not execute IPC or
validate hardware. Run after building the console's staged ABI headers:

```sh
cc -std=gnu17 -Wall -Wextra -Werror -O2 \
  -idirafter userspace/include \
  -idirafter obj/console/userspace/include \
  common/format.c userspace/applications/console/commands.c \
  userspace/applications/console/memory_commands.c userspace/runtime/memory.c \
  userspace/applications/console/system_commands.c userspace/runtime/system.c \
  userspace/applications/console/usb_midi_commands.c \
  userspace/runtime/observation.c userspace/runtime/usb_observation.c \
  userspace/runtime/midi_observation.c \
  tools/console_support_test.c -o /tmp/orgos-console-support-test
/tmp/orgos-console-support-test
```

It checks full-width signed/unsigned formatting, length modifiers, bounded
padding, compatibility with trusted output and immediate sink-failure
propagation. Parsing checks include full-width boundaries, overflow,
complete tokens, exact hex bytes and unchanged destinations on rejection.
Dispatcher checks establish literal echo, full-width presentation and no
service invocation for malformed USB subcommands. Output failures at each
position must stop the command without further callbacks.

For on-device presentation acceptance, build/publish `make APP=console`,
copy `kernel8.img` to the Pi and cold boot. Require normal boot output,
numeric memory reporting and the trusted `help`/`uptime` output. Launch
`terminal console` and run:

```text
help
context
uptime
usb auto status
echo %llu remains literal
usb auto on extra
usb auto on
exit
```

Require complete CRLF output with unchanged command meanings, the selected
context ID, plausible uptime and structured USB status. Help spans several
128-byte presentation batches. Malformed `on extra` prints usage; ordinary
launch's complete `on` reports permission denied. Neither changes policy.
After exit, press Enter at the recovery guard and keep the completion notice:
require EXITED with status zero before explicit reset. Check that ordinary
USB/MIDI foreground operation continues while using the EL0 console.
These target observations remain developer acceptance work; a host PASS or
successful image validation cannot establish them.

## Memory information checks

Build and validate both selections:

```sh
make -j4 APP=diagnostic profile
make APP=diagnostic userspace-check
make -j4 APP=console profile
make APP=console userspace-check
python3 -B tools/memory_information_test.py
python3 -B tools/application_capacity_test.py
```

The focused memory fixture links the actual startup cache, inventory cache,
handler, observation grant, public client, formatter and EL0 command handlers.
Only trusted caller/claim, FDT and MMU observations are modeled. It uses the
real page allocator to verify overlap deduplication, out-of-RAM reservations
and temporary allocation/free accounting. Cases include all static inventory
capacities, high addresses, invalid/unavailable startup observations and old
revision encoding, exact request/reply bounds, malformed encodings and client
errors, denied reply preservation, record termination and output failure.
Mailbox stubs abort if called; FDT parsing is checked to occur only at init.
The existing context fixture separately tests the real lifetime/claim gates
for memory grants across EXIT, faults, watchdog interruption, pending cleanup,
peer isolation, reset and replacement. Neither fixture proves hardware IPC.

For address/undefined-behavior sanitizers, prefix either Python command with
`CC='cc -fsanitize=address,undefined -fno-omit-frame-pointer'` and
`ASAN_OPTIONS=detect_leaks=0`. Keep native results separate from Pi acceptance.

Cold boot each selection on the physical Pi 4B. Save boot board revision,
installed estimate, ARM allocation, UART fallback notice and mapped/accounting
evidence. At EL1, with both contexts EMPTY, run the fixed `ipc` procedure: require memory
wire/source comparisons, authorized records, ungranted aggregates, denied
peer/stale observations, controlled allocator accounting and reply/backing
guards to PASS. Its source comparisons use genuine APPLICATION claims and
the production staged transport, but synthetic request arguments. Then run
the retained syscall, IPC integration, user-memory, mapping and watchdog
procedures under their existing contracts.

For the console selection, launch at EL1 with `terminal console 0` and run
these application commands:

```text
help
memory
fdt memory
physmem
page
exit
```

Require public sizes/counts and source labels, cached firmware values agreeing
with boot evidence, and explicit restriction of physical addresses/records.
After normal terminal recovery, inspect and reset only the exited context.
Launch `terminal console 0 memory-observe` and repeat. Require authorized
startup ARM base/end, complete firmware and processed inventories, correct
provenance and END traversal. Installed estimate, ARM allocation and mapped
bytes may differ legitimately. Reservation records can overlap or lie outside
RAM; allocator reserved/free counts must match their authoritative owner.

Exit, reset, and launch without the option again: detailed observations must
be denied. Repeat using context 1 and with both independent grant options.
Require USB policy control only when explicitly granted; memory authority
alone must not authorize USB changes. Invalid/duplicate launch options and
malformed application command arguments must perform no requested operation.

At EL1 verify `memory`, `physmem` and `fdt memory` are no longer observation
paths, and bare `page` prints usage. FDT metadata/DMA observations are also
EL0 operations. Retained `page test`, `page runtest`, the fixed `mapping` procedure and other
architecture diagnostics must retain
their documented results and execution contracts. Continue ordinary UART,
USB and MIDI activity while traversing inventories; require foreground
progress and no spurious execution watchdog timeout. Source inspection and
native verification do not establish hardware acceptance of frontend removal.

## System information checks

Build both selections and validate the public dependency boundary:

```sh
make -j4 APP=diagnostic profile
make APP=diagnostic userspace-check
make -j4 APP=console profile
make APP=console userspace-check
python3 -B tools/system_information_test.py
python3 -B tools/memory_information_test.py
python3 -B tools/application_capacity_test.py
```

The system fixture links the real handler, boot caches, instance grants,
deferred control, public decoder, formatter and EL0 command handlers. It
also runs the actual system, USB policy and USB/MIDI observation sections
of the fixed `ipc` procedure with production controlled copies and staged transport,
modeling context entry/claim edges. The policy handler and grants are real;
the sequencing fixture supplies fixed USB/MIDI observation replies. The
separate observation fixture exercises their production handlers. The
entry model exits an application resumed after a substituted startup
error, requiring a fresh instance for the next diagnostic phase. Whole-peer
snapshots finish before termination; a separate check requires controlled
copies from the terminated requester to remain denied. It
models hardware and context/claim observations. It covers every operation's
shape/capacity/reserved-field rejection, grant separation, absent/unavailable/
unsupported observations, stale identities, denied reply preservation,
client malformed data, request cancellation before execution, idle rejection,
audit reset/retention/lifetime and output failure without later IPC calls.
It also links the retained PCI dispatcher with fail-on-use hardware test
stubs, plus the real IRQ dispatcher with modeled acknowledgement/device edges
to check the sticky last-MSI validity flag and unchanged frame/EOI behavior.
The existing lifetime fixture exercises both new grants through actual context
EXIT/fault/watchdog/reset/reuse paths with modeled architecture transitions.
Native command rendering is explicitly labeled and is not target execution.

Run each Python fixture with
`CC='cc -fsanitize=address,undefined -fno-omit-frame-pointer'` and
`ASAN_OPTIONS=detect_leaks=0` for sanitizer coverage. This cannot prove MMIO,
IRQ timing, EL0 execution, peripheral progress or real exception integrity.

Cold boot each selection on the physical Pi 4B. With both slots EMPTY and
terminal KERNEL, run the fixed `ipc` procedure, the fixed `ipc-integration` procedure, the fixed `syscall` procedure,
the fixed `user-copy` procedure and the fixed `mapping` procedure: require PASS and idle mapping/claim
restoration. The system cases in the fixed `ipc` procedure use genuine APPLICATION claims
and production staging, compare FDT/cache/context sources, test
restrictions and capacity rejection, and cancel an accepted IRQ request
after trusted termination. They do not enter a permanent artificial
application or silently arm IRQ capture. Existing USB policy SET cases
retain their documented side effects.

Publish `make APP=console`, cold boot, and launch `terminal console 0`.
At the actual EL0 prompt run:

```text
help
fdt
fdt dma
cache
irq
el0ctx status
el0ctx status 0
terminal
terminal status
kmap
kmap audit
pci
pci dma
pci interrupts
pci msi
pci msi irq
pci msi mode
memory
page
```

Require useful public geometry/counters/identity/state, explicit restrictions
for raw data and controls, no privileged address disclosure, and continued
console/USB/MIDI operation. Confirm cache/FDT values against authoritative
boot/fixed-test evidence, public context identity against `context`, and
terminal state against actual handover. A missing/unobserved record must not
be printed as a successful zero-valued observation. Retain the UART transcript.

Exit normally, press Enter for EL1 recovery, reset only the completed slot,
and launch with all required explicit grants:

```text
el0ctx reset 0
terminal console 0 memory-observe irq-control audit-control
```

Repeat the observations. Require firmware DMA cells/decoded addresses distinct
from programmed OrgOS inbound aperture, exact PCIe identity/capability/MSI
readbacks, and separate IRQ delivery/foreground notification statistics.
Check raw registers and addresses against the authoritative retained/fixed
procedure output and known platform configuration. No observation may change
MSI mode, DMA configuration, terminal ownership or allocator policy.

Run `irq arm`, require PENDING acceptance followed by COMPLETED arming, and
`irq status` if still pending. Generate ordinary UART input and active MSI
traffic, then inspect `irq`: require real source, completed dispatch/EOI and
verified interrupted state. Unobserved EL0 delivery is not a PASS. `irq clear`
requires its own control grant and must remove both regimes' retained records.
Record syscall/command elapsed time and foreground progress under normal and
busy input; distinguish UART serialization time from handler execution. No
absolute EL1 latency bound follows from native tests or the EL0 watchdog.

Run `kmap audit start`, repeated start, status, stop and repeated stop. Require
reset on each start, accumulation only while active, retained counters on stop
and unchanged mapping policy. IPC observations and output contribute activity;
do not expect old privileged-command counter values. Start, exit and relaunch
without audit authority: public observations must show the measurement still
active, while start/stop deny. A newly explicitly granted instance can stop it.

Repeat launches with each grant alone. Observation must not authorize IRQ,
audit or USB changes; each control grant must authorize only its own domain.
Test malformed/trailing/duplicate options and commands; require no mutation.
Repeat in context 1 and inspect a retained completed/faulted/timed-out context
from the other console slot using instance-qualified getters. An EMPTY slot
has no instance; replacement must never reuse an old grant or detail identity.
The host fixture separately forces replacement between public and detail calls.

Select the development `watchdog` procedure with trusted slot 0 and 1
in separate boots, under its EMPTY, quiescence and IRQ-enabled contracts;
inspect retained evidence
before reset. Use a subsequent authorized EL0 observer for `irq` and context
timeout detail. Timer capture must preserve original interrupted state and
identify a separately authorized continuation. UART/MSI capture must retain
ordinary return policy. Unexpected corruption remains fatal by source review;
do not deliberately generate unowned exceptions in a working session.

Verify migrated EL1 paths now reject or print usage: fdt/cache/irq, context
status, terminal ownership status, bare kmap/audit and PCIe observations.
Retained `svc`, `el0`, context start/resume/reset, `page test`, `page runtest`,
the fixed `mapping` procedure, mapping/backing diagnostics, `pci dma test`, `pci msi test`,
`pci msi repeat-test`, `pci msi mode on/off`, USB/MIDI diagnostics and
`terminal recovery` must retain their documented contracts. In particular,
`pci dma msi mode on` and other malformed paths must not enable MSI.
Continue physical UART, USB and MIDI use throughout; require foreground
progress and no spurious execution timeout. Frontend retirement remains
subject to these developer hardware acceptance results.

## Execution watchdog checks

Build/check both selections and run the focused host command described
below. It models deadline IRQs through the actual watchdog,
context interruption and lifetime implementations: early tokens, wrong
peer/entry receipts, EL1 delivery, same-instance re-entry, timeout evidence,
continuation preservation and cleanup-gated reuse. These synthetic cases
do not prove hardware interruption or architecture register behavior.

On the physical Pi 4B, cold boot each selection. Require no timer-unavailable
warning. With both slots EMPTY and terminal KERNEL, run:

```text
make FIRMWARE=development DIAG=watchdog DIAG_CONTEXT=0
```

Require EL1 physical-timer delivery PASS, then involuntary interruption PASS.
The first part programs an actual one-millisecond CNTP interrupt at EL1;
the second enters an infinite, nontrapping EL0 workload using the production
APPLICATION execution path. Check budget ticks, observed IRQ interval,
deadline lateness and IRQ-to-foreground-C ticks. Convert with the reported
frequency; preserve the numerical output as acceptance evidence. A host
PASS, readable counter or configured PPI is insufficient evidence.

Allow normal terminal reclamation and retain timeout evidence. Rebuild
and cold boot the other trusted slot selection:

```text
make FIRMWARE=development DIAG=watchdog DIAG_CONTEXT=1
```

Require EXITED/TERMINATED, EXECUTION TIMEOUT, COMPLETE after reclamation,
correct instance/entry, IRQ vector 9 evidence, known interrupted PC/PSTATE/SP,
no kernel mismatches, idle mapping validity and an untouched/reset test peer.
The fixed procedure checks all 31 GPRs, pending reset/replacement refusal,
authority denial and source quiescence before returning. An observed timer
IRQ record must retain the original EL0 frame and identify an owned watchdog
continuation. If UART/MSI was the first EL0 IRQ, its record instead requires
ordinary preservation PASS; the timeout evidence still establishes expiry.
Repeat in both slots, resetting only after inspecting retained evidence.

Run the fixed `syscall` procedure, the fixed `ipc` procedure, the fixed `ipc-integration` procedure, the fixed `user-copy` procedure, the fixed `mapping` procedure,
the existing cooperative/serial EL0 diagnostics and contained-fault tests.
Require their usual PASS outcomes. Use authorized EL0 `irq arm` with UART input
and existing MSI checks to retain EL1/EL0 ordinary-interrupt preservation.
Do not generate unowned exceptions on a working session merely for coverage:
existing panic/unexpected-source code remains fatal by source inspection.

For the diagnostic application, perform its four normal entries through
status-zero EXIT; require no timeout. For the console, launch with and
without USB policy grants, exercise commands, editing and repeated I/O, then
exit normally. Repeat under representative UART input and existing physical
USB/MIDI activity. Require continued operation without spurious timeout,
no inherited grants/deadlines and normal receive-epoch recovery.

Record normal-entry maximum, programming/disarming samples, budget and
expiry/continuation intervals from the fixed watchdog report (or authorized EL0 `irq`) and the fixed procedure.
Ten milliseconds is provisional: confirm comfortable normal-entry margin
and record UART overruns/MIDI loss and foreground behavior under the tested
load. No numerical target durations have been established by host checks.
See [timer, race and measurement contracts](execution-watchdog.md). A failed
EL0 interrupt path can require a manual reboot; no system watchdog is added.

## Instance lifetime checks

Build/check both application selections as below. The same focused host
command also runs the production lifetime, resource, terminal, authority,
EXIT dispatch and USB policy handler implementations against the temporary
checked image:

```sh
python3 -B tools/application_capacity_test.py
CC='cc -fsanitize=address,undefined -fno-omit-frame-pointer' \
  ASAN_OPTIONS=detect_leaks=0 python3 -B tools/application_capacity_test.py
```

The lifetime fixture models AArch64 transition/root observations and UART
discard completion. It drives the actual owned exception and syscall paths
for EXIT and fault, plus trusted cancellation. Holding the modeled UART
receive boundary incomplete creates genuinely pending terminal ownership:
production reset, direct application replacement and diagnostic admission
all reject. Complete info/frame and both contexts' full backing snapshots
must remain unchanged across rejection and repeated cleanup attempts.
Release permits cleanup and fresh admission. It also checks pending-grant
cancellation, peer/stale/replacement denial, immediate revocation without
UART work, persistent policy, claim exclusion and diagnostic reset/exit.
There is no artificial resource in normal firmware operation. No current
subsystem reports BLOCKED; the explicit owner contract supports that result
for future retained unsafe ownership. Host checks do not execute EL0 or
establish physical receive-epoch and exception correctness.

On each physical Pi 4B image, begin with both contexts EMPTY and KERNEL
terminal ownership. Run:

```text
make FIRMWARE=development DIAG=ipc
make FIRMWARE=development DIAG=syscall
make FIRMWARE=development DIAG=user-copy
make FIRMWARE=development DIAG=mapping
terminal recovery
```

Require every diagnostic PASS, idle mapping restoration, no service claim,
both contexts EMPTY and unchanged terminal ownership. the fixed `ipc` procedure includes
trusted termination, immediate grant denial and direct replacement without
inherited authority; policy changes made by its existing SET cases remain
intentional. Test-owned contexts only may be reset by these procedures.

For the diagnostic selection, admit the application and perform its four
explicit resumes through status-zero EXIT. Require EXITED, TERMINATED and
COMPLETE before direct `el0ctx application start 0`; require a larger fresh
instance and no inherited grants. Inspect then reset. Run the existing
fixed `context-fault` development procedure, which prints its fixed evidence:
require FAULTED,
TERMINATED, COMPLETE and retained fault evidence, followed by explicit
reset. These fixed diagnostics cannot acquire application USB authority.

For the console selection, launch `terminal console 0 usb-policy`, change
USB automatic-enumeration policy and exit. After the normal receive-epoch
handover and Enter recovery guard, inspect the context: require retained
exit status, TERMINATED and COMPLETE. Reset, launch without `usb-policy`
and require SET denial while the previously selected policy persists.
Repeat in context 1. Existing terminal type-ahead and continuous-input
checks still apply: neither ordinary consumer runs during handover, the
receive boundary is never skipped, and continuous input may postpone
reclamation indefinitely. Confirm USB/MIDI service remains operational.

## Static application capacity checks

Build the two normal selections and check their products after each build:

```sh
make -j4 APP=diagnostic profile
make APP=diagnostic userspace-check
make -j4 APP=console profile
make APP=console userspace-check
python3 -B tools/application_capacity_test.py
```

The focused capacity check builds temporary ELF/payload fixtures with
multi-page code/constants, initialized data beyond two pages and BSS in
later writable pages. It checks the production linker and packaging logic
at full capacity and beyond each bound, including malformed LOAD/BSS
extents and nonzero padding. Fixtures never replace either application or
publish firmware. CROSS selects the target tool prefix; CC selects the
native compiler for the host mechanism check.

The host check compiles the actual descriptor, mapping construction/exact
validation, admission and controlled-copy implementations against that
payload. Only hardware/root observations and trusted address conversion
are modeled. It verifies all writable leaves and permissions, missing or
corrupt intermediate leaves, absent immutable capacity, guards/aliases,
multi-page copies, template initialization, full-range scrubbing, peer
preservation, descriptor rejection and transactional admission rejection.
It does not execute AArch64 instructions or prove hardware translations.

For physical acceptance, copy `obj/diagnostic/kernel8.img` to the Pi boot
partition as `kernel8.img` and cold boot; repeat with
`obj/console/kernel8.img`. Check boot memory reporting: 131072 text capacity,
32768 constants capacity, 16384 writable capacity per context and 32768
total private data bytes. Existing stacks total 8192 bytes. Occupied code,
constants, template and BSS are distinct from those capacities. Image
reservation includes all backing and must end below `0x01000000`.

At the physical Pi 4B EL1 diagnostic prompt, with both slots EMPTY, run:

```text
make FIRMWARE=development DIAG=mapping
make FIRMWARE=development DIAG=user-copy
```

Require valid high/idle mappings, high-C result 42, both application mapping
reports PASS, backing/admission PASS, final application mapping PASS and
user-memory PASS with no failed checks. The mapping diagnostic probes the
first/last byte of every occupied immutable and all four writable pages,
their permissions and absent physical aliases. It also checks guards and
unused capacity. The copy diagnostic exercises every internal writable
boundary, rejects region/padding/alias access and poisons/reuses complete
backing extents. Both slots must finish EMPTY with idle mappings restored.
Never reset an unrelated workload merely to start these checks.

Then use the normal application path: four explicit diagnostic application
entries through EXIT, or `terminal console`, help/context/uptime/USB status
and exit on the console selection. Require status zero and normal terminal
reclamation. Confirm existing USB/MIDI foreground operation continues.
No new hardware acceptance is implied by the host/build checks.

## USB and lower MIDI observation acceptance

Build both profiles and validate their staged public headers/images:

```sh
make APP=console profile userspace-check
make APP=diagnostic profile userspace-check
python3 -B tools/usb_midi_observation_test.py
python3 -B tools/memory_information_test.py
python3 -B tools/system_information_test.py
```

The focused USB/MIDI procedure executes production history and enumeration
code, actual cable 15 queue overflow, trusted handlers, live-instance grant
checks and public codecs. Hardware/context observations are modeled in the
protocol fixture. Queue inspection is checked against complete private
state; payload is not included in the wire schema. The fixtures do not
establish physical transfers, timing, boot or AArch64 EL0 execution.
Optional native sanitizers use `OBSERVATION_TEST_FLAGS`, for example
`-fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie`.
Under a ptrace-based runner, use `ASAN_OPTIONS=detect_leaks=0`; leak
detection cannot run there. These fixed procedures allocate no heap.

On the physical Raspberry Pi 4B, first run the fixed `ipc` procedure with both contexts
EMPTY and normal USB/MIDI foreground servicing. Require zero failures and
successful policy restoration. New cases compare capacity/loss values
against authoritative getters and exercise restricted versus public
requests under genuine APPLICATION claims. The printed single-sample USB
resource/MIDI loss handler times exclude UART, formatting and EL0 runtime.
They are observations, not worst-case or hard real-time bounds. Retain
the fixed `ipc-integration` procedure, memory/system command and watchdog acceptance checks.

Boot the console profile. Use `terminal console 0` for public controller,
topology, devices, history metadata and basic capacity; restricted portions
must print the grant requirement without raw addresses or MIDI data.
After normal exit, reclaim/reset the slot using the existing lifecycle
procedure before replacement. Launch `terminal console 0 memory-observe`
for all observation commands listed in
[USB/MIDI observations](usb-midi-observations.md#console-and-acceptance).
The existing `usb-policy` grant remains separate and is not implied by
memory-observe. No new service may change USB/MIDI policy.

Compare decoded capabilities/root ports/resources against known boot and
fixed xHCI diagnostic evidence. Topology must explicitly disclaim physical
socket pairing and SuperSpeed discovery. Run without a device and with
normal USB-MIDI traffic; unused records must not end managed traversal,
and missing attachments must be explicit. Compare receiver, aggregate and
all cable-local counts with actual traffic/backpressure tests. Repeated
inspection must leave queued events, pending ABORT and receiver ownership
unchanged. Output accepted, USB confirmed, queued/in-flight, and boot loss
counts must remain separate; no output claims external organ delivery.

Capture index/incarnation and generation, disconnect/reconnect the device,
then query the old identities using a narrowly scoped diagnostic client
or debugger-controlled request between calls. Require STALE rather than
replacement data; rediscovery must show a new incarnation and the existing
new-generation behaviour. Include a pre-generation failed-discovery record
and safe rejected-record rearm. Do not provoke unsafe slot reuse merely
to produce evidence. An uncertain teardown must remain owned/quarantined
after repeated status inspection and terminate normally only after the
existing controller-confirmed cleanup steps.

Produce more than 16 real hub change notifications. Repeated dumps and
two eligible observers must not consume history. Old sequences must be
LOST and displacement/unread overflow separately visible. During ongoing
changes, a dump must finish within its captured maximum of 16 records or
report displacement, rather than chasing latest. Cached hub/admission
views must show absent/invalid evidence before capture and show recorded
time/epoch thereafter; use the retained EL1 live refresh separately.

Run normal MSI service and the existing polling-mode acceptance procedure,
then rerun observations and retained xHCI/MIDI/DMA/fault diagnostics under
their documented ownership restrictions. Check UART responsiveness,
watchdog behaviour, automatic enumeration/attachment and memory/system
regression. For large topology/history/cable traversals, record elapsed
wall time externally from command submission to final prompt, UART baud,
traffic load, watchdog status and the handler samples above separately.
Total console time includes UART/formatting and service interleaving.
No target timing or physical acceptance is implied by native passes.

## Authorized subsystem policy acceptance

Build/validate both existing selections, then run the focused procedures:

```sh
make APP=console profile
make APP=console userspace-check
make APP=diagnostic profile
make APP=diagnostic userspace-check
python3 -B tools/policy_test.py
python3 -B tools/application_capacity_test.py
python3 -B tools/system_information_test.py
python3 -B tools/memory_information_test.py
python3 -B tools/usb_midi_observation_test.py
```

`policy_test.py` executes actual scalar owner setters and the MSI owner's
register/event ordering through fixed native edges, including preparation
and handshake failure stages, 32-pass exhaustion, verified disarm and
retained uncertainty on repeated disable. Policy handlers, clients, grants,
trusted console admission and checked EL0 presentation run against modeled
contexts/subsystems. The lifetime fixture exercises the new grants and
policy persistence through real context exit, fault, watchdog, reset and
replacement with modeled architecture/hardware. Native output is labeled.
Optional sanitizers use `POLICY_TEST_FLAGS`, for example
`-fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie`.
Use `ASAN_OPTIONS=detect_leaks=0` under a ptrace-based runner.

Use `make APP=console` to select the console firmware before installing it.
Record serial output and physical receiver evidence. At EL1, with both
contexts EMPTY, run the fixed `ipc` procedure and the fixed `ipc-integration` procedure; require zero failures
and the existing USB-policy restoration. Launch `terminal console 0`.
Run `usb auto status`, `midi auto status` and `pci msi mode`: public policy
and mode fields must print; restricted observation portions may deny.
Without control grants, all of these must deny and leave state unchanged:

```text
usb auto off
midi auto off
pci msi mode off
```

Exit, press Enter for recovery, and `el0ctx reset 0`. Launch one permission
at a time (`usb-policy`, `midi-policy`, `msi-control`), run its setter and
attempt the other two. Only the granted domain may change. A launch with
`memory-observe` or `irq-control` must still deny all three controls. Exit
and replace the console without grants; established policy must remain,
while mutation authority must be absent. Repeat termination checks using
the fixed lifetime/watchdog diagnostics under their existing prerequisites.
Do not reset an active unrelated workload to make a test start.

For connected-device tests, launch:

```text
terminal console 0 usb-policy midi-policy msi-control memory-observe
```

Capture `usb devices`, `usb resources`, `usb transfers G`,
`midi rx status G`, `midi input status G`, `midi output status G` and
`midi output losses` for the actual generation G under real MIDI traffic.
Disable USB enumeration and MIDI attachment. Existing devices, owners and
continuing MIDI traffic must remain operational; counts may advance and
must not be cleared. New automatic work must respect disabled policy.
Exit to EL1 while MIDI attachment remains off and exercise an available
explicit logical-port open under its existing definition/ownership
contract; disabling automatic attachment must not itself refuse the open.
Do not displace an existing owner merely to make this case pass.

Reconnect a supported device with automatic policy disabled, observe the
pending/admission evidence, then re-enable USB enumeration and MIDI
attachment. Ordinary foreground work must resume without an immediate
attachment/enumeration completion claim from SET. Restore the desired
policy explicitly; exit alone does not restore it.

While USB/MIDI traffic is active, run `pci msi mode off` then `on`, repeating
the pair several times and observing `pci msi irq` and `pci msi mode`
between transitions. A transition from enabled to disabled must say
"disarming verified" and normal polling must continue. Repeated off must
say "already disabled: no new verification". Enable must report established
enabled state; repeated on must report rejection. Hardware IRQ counts and
foreground-consumption observations must remain distinct and advance when
traffic produces work. Existing transfer/queue ownership must remain valid.

If disarming fails, retain the fault/disarm/USB-availability evidence; do
not treat mode.enabled=No as safe polling or repeatedly request a transition
to hide failure. Use the fixed native failure cases for faults unsafe to
provoke physically. Run retained physical MSI delivery/rearming, transport,
DMA and fault diagnostics only under their documented exclusive conditions.
Diagnostic firmware retains its EL1 policy controls for that purpose.

Record returned owner-operation timings for initial/repeated enable and
disable under idle and active traffic. Those intervals cover only the
owner setter inside trusted IPC; authorization, snapshots, encoding/copy,
EL0 formatting and UART are excluded. Record external command wall time,
UART baud, traffic load, service continuity, IRQ/watchdog status and any
receiver losses separately. No target measurements or hard real-time bounds
are established by the host passes. Actual EL0 execution and physical
MSI/polling/MIDI continuity remain developer target-acceptance requirements.

## Deferred USB hardware acceptance

Run `python3 tools/usb_requests_test.py` for the production request owner,
IPC handler, public clients and console commands against modeled hardware
and contexts. It checks four-port boundedness/rotation, idle-root and claim
exclusion, malformed/denied/short-capacity nonmutation, exact target staleness,
recorded attempts, partial recovery, failed/stale freshness, independent
grants, acknowledgement, displacement, lost replies, exhaustion and checked
presentation. `python3 tools/application_capacity_test.py` additionally
exercises queued cancellation through actual context EXIT, fault, watchdog
and trusted-termination mechanisms, retained evidence, replacement authority
and terminal reuse barriers. Mid-owner death is injected in the native
fixture; it is not a physically possible normal application interleaving
inside the current synchronous foreground owner. These tests do not prove
AArch64 EL0 execution, controller/DMA behavior or target latency.

Build/check both application selections as above. For physical acceptance,
copy the **console** image, cold boot the Pi 4B with the supported internal
hub path, disable local terminal echo, and retain the full serial transcript.
Do not run an exclusive transport diagnostic concurrently with an ordinary
MIDI owner. Existing diagnostic execution contracts still apply.

1. At EL1, launch `terminal console 0`. Run `usb hubports cached`,
   `usb enumerate port 1`, `usb hubports` and `usb recover 1`. Hardware
   commands must report rights denied and adopt nothing. Exit, press Enter
   at recovery, inspect completion as needed, then `el0ctx reset 0` before
   relaunch. Repeat a launch with `usb-policy midi-policy msi-control
   memory-observe`; these independent grants must still deny hardware work.
   Use `usb requests` as an observer to confirm no new records.
2. Launch `terminal console 0 usb-hardware`. Run `usb hubports`, then
   `usb requests`. Expect four distinct nonzero accepted IDs or explicit
   per-port rejection/unavailability. Never treat acceptance as hardware
   success. Requests progress without an application wait loop. For each
   printed port/ID run `usb request status PORT ID` twice, then
   `usb request timing PORT ID`. Expect stable retained identity/outcome,
   fresh status/time only on successful refresh, and no repeated operation
   from inspection. Compare physical port connection/power with observations.
3. Run `usb request ack PORT ID` twice on a terminal record. Expect NEW then
   AGAIN, preserving the same result. An active request returns BUSY.
   Run `usb hubports` again. New accepted IDs replace only terminal records;
   status on an old ID reports displaced evidence, never the new payload.
   `usb requests` reconciles current records if an earlier ID was not saved.
   Replacements increase; unacknowledged displacement increases only for
   evidence replaced before ACK. Busy timing is deterministic in the native
   fixture; manual typing may only observe terminal records.
4. To test explicit enumeration safely, first return to EL1/reset the
   completed context, then launch with `usb-hardware usb-policy
   memory-observe`. Disable auto enumeration with `usb auto off`. Connect
   the supported test device on a known managed port N and submit
   `usb enumerate port N`. Inspect its returned ID and `usb devices` /
   `usb enumstate record INDEX`. Expect normal existing admission, identity,
   stage and retained result. A repeated explicit request for the same
   recorded target must report recorded attempt without a second attempt.
   Enable `usb auto on`; inspect automatic attempts and verify ordinary
   automatic enumeration still works across a safe disconnect/reconnect.
   A queued old connection must become STALE, never enumerate a replacement;
   the narrow timing window is covered deterministically by the fixture.
5. For a live generation G, run `usb lifecycle port G`; inspect the request
   for newly acquired status and separately retained notification evidence.
   Then disconnect/reconnect and retry the old G: reject an absent/stale
   target. A controlled failed GET_STATUS must produce FAILED or STALE,
   zero fresh fields and no fresh-valid bit; do not intentionally corrupt
   DMA or release uncertain resources to manufacture the failure.
6. Recovery requires a safely obtained, eligible failed-enumeration
   generation. Inspect `usb recover status G`, then `usb recover G` and its
   request. Ineligible/unknown/uncertain ownership must remain denied.
   Successful arming reports recovery still continuing, not completed.
   Inspect `usb lifecycle status G` until its existing executor is terminal;
   gate-closed/unarmed or blocked/faulted state requires diagnosis, not a
   blind retry. Never reuse a slot, buffer or waiter until existing owners
   prove it safe. Native fixtures cover gate failure and partial arming
   where physical failure injection is unsafe or unavailable.
7. Exit with retained results, press Enter, and launch context 1 with
   `memory-observe`. It may inspect old context-0 records; it cannot ACK or
   submit. A fresh hardware-only replacement cannot impersonate the old
   requester. Reset/relaunch still obey EMPTY and terminal cleanup rules.
   Check retained watchdog/fault evidence and the existing the fixed `ipc` procedure,
   the fixed `ipc-integration` procedure, the fixed `syscall` procedure, the fixed `user-copy` procedure and the fixed `mapping` procedure at EL1
   under their documented quiescent/EMPTY preconditions. These existing
   diagnostics are regressions; the native request fixture covers new
   protocol/execution-boundary combinations.
8. Repeat ordinary operations in polling and MSI modes using the independent
   `msi-control` grant and `pci msi mode off|on`. Verify automatic USB/MIDI
   policy, endpoint observations, UART and watchdog regression. Confirm the
   redundant EL1 hardware syntax is absent in console firmware. Diagnostic
   firmware retains exclusive-setup paths and the fixed transport, EP0,
   cancellation, exact-address DMA and physical MSI procedures.

Operational latency is a required separate acceptance record. Capture
request timing before and after representative successful, failed and safe
existing timeout paths. Record submission, admission delay, owner duration,
first terminal inspection delay and boot maximum MIDI-service gap. Use a
cold boot for each comparable case because that maximum includes all
foreground/EL0/UART activity and does not reset on ACK. Controller/service
failure can prevent further ordinary boundary measurements; record that
limitation instead of a zero stall estimate.

Repeat with representative permitted active MIDI traffic and a known
external peer, using existing MIDI operational diagnostics with their
ordinary ownership. Log `midi input status G`, `midi output status G` and
`midi output losses` before/after, including overflow, backlog, confirmed,
not-submitted and submitted-unconfirmed loss. Do not bypass exclusive
ownership to force a concurrent measurement. Sample `uptime` and
`usb lifecycle status G` from arming through terminal teardown for a sampled
continuing-lifecycle interval; label sampling and UART overhead. Measure
serial command/prompt response externally, separately from handler/owner
microseconds. Report incompatible ownership scenarios and unexercised
failures explicitly. Hardware completion does not prove external MIDI
receipt. No measured maximum or EL0 watchdog establishes an EL1 execution
or hard real-time bound. Remaining synchronous waits are documented in the
[request contract](usb-hardware-requests.md).

## Public MIDI resource acceptance

Run `python3 tools/midi_resources_test.py` for the fixed native production
procedure. It uses the actual registry, native port I/O, input/parser queues,
output service, trusted resource table, service handler, public clients and
console handlers. USB/controller/context edges are modeled. It fills 32
records per instance and all 64 global rows across reconnect generations;
a narrowly injected owner association distinguishes the global-capacity
result from the two-context per-instance limit. It checks real retired-event
tagging and finite storage loss, connection-history overflow, cable-local
loss, accepted output preservation, peer denial, native SysEx close refusal,
blocked cleanup, authority, malformed messages/replies and exhaustion.
No public event or SysEx operation is introduced by this procedure.

`python3 tools/application_capacity_test.py` additionally exercises production
context EXIT, fault, watchdog and trusted termination, with the real resource
table/barriers and a controlled native-close refusal. It proves that reset
and direct replacement still reject after terminal handover, preserves old
backing/evidence while pending, and permits reuse after safe release. This
models the native refusal; it is not physical USB/DMA or SysEx death cleanup.

Optional ASan/UBSan flags are `MIDI_RESOURCE_TEST_FLAGS`, for example
`-fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie`.
Use `ASAN_OPTIONS=detect_leaks=0` where host tracing prevents LeakSanitizer.
Build and image-check both existing application selections. These automated
checks do not establish actual AArch64 EL0 execution or physical MIDI behavior.

For physical acceptance, cold boot the **console** image on the Pi 4B with
the supported USB-MIDI device and normal UART settings. Keep a full terminal
transcript. Public MIDI event I/O is absent; preserve native physical
verification and its exclusive ownership preconditions.

1. At EL1, launch `terminal console 0` without grants. Run `midi port list`
   and `midi port resources`. Both are ordinary application observations;
   empty lists are valid. `midi port bind 1 in G 0` and `midi port dequeue 1`
   must deny missing provisioning authority (an absent ID may be reported
   before the console attempts dequeue). Exit, press Enter at recovery,
   retain completion evidence, then reset context 0 before relaunch. Other
   policy/USB/observation grants must not authorize provisioning.
2. Launch `terminal console 0 midi-provision memory-observe midi-policy`.
   Use `usb devices` to identify live generation G and supported cables.
   Run `midi auto off`, then `midi port bind 1 in G 0` and
   `midi port bind 2 out G 0`. Creation must identify a serial and distinguish
   BOUND, UNBOUND and AMBIGUOUS. Native hardware preconditions still apply;
   failed/stale generation or unsupported cable must not silently retarget.
   A repeated bind to occupied ID reports BUSY, preserving its serial.
3. Run `midi port change 1` twice and compare transition pending/drop counts.
   Ordinary observations do not dequeue history. Under the provisioning
   grant, `midi port dequeue 1` explicitly consumes the oldest shared
   transition, or reports EMPTY. This affects all history consumers; save
   evidence before dequeue. Verify `midi port list` and `midi port status 1`
   remain observational and report the current binding separately.
4. Exit/reset the completed console and launch `terminal console 0` with no
   grants. Definitions persist across application lifetime. With automatic
   attachment still off, `midi port open 1` and `midi port open 2` must acquire
   permissions or give an explicit native admission failure. Save both
   public resource IDs. `midi port resources` must recover them independently
   of any previously printed reply. Reopening a current logical definition
   reports BUSY; it does not replace the record. `midi port clear 1` is denied
   without provisioning authority even though this instance owns a resource.
   Inspect `midi port resource R` and the selected input queue/loss fields.
5. With an input resource R retained, send a small known MIDI prefix from an
   external peer, disconnect and reconnect the device, and inspect
   `midi port status 1` / `midi port resources`. The original resource must
   keep its serial/generation, become DISCONNECTED and retain eligible old
   input evidence. Once binding has a new generation, explicitly open port 1
   again. Its new resource ID is distinct. `midi port close 1` must reject
   ambiguity; use `midi port close resource OLD_R`. Closing the old open must
   preserve the new resource. Repeating old close returns STALE. No public
   event reading is claimed; exact token ownership and finite retirement
   behavior are exercised by the production native fixture.
6. Open several permitted logical resources and exit normally without closing
   them. Foreground cleanup must release permissions and eventually complete
   the terminal/context handover. At EL1, preserve termination evidence;
   a fresh context-1 console must not inherit old IDs or provisioning grants.
   Its owner list starts empty, and old released IDs report STALE. Actual
   simultaneously live peer denial and capacity saturation are covered by
   native fixtures; ordinary manual launch serializes terminal ownership.
   Do not claim that sequential consoles physically prove concurrent-peer
   checks. Fault/watchdog and genuinely pending barriers are covered by the
   production context fixture; retain existing target watchdog regressions.
7. After closing public resources, use an explicitly granted provisioning
   session to clear definitions. An open or retained resource must produce
   BUSY, never forced cross-owner close. Native claims also block removal.
   Stale expected-serial and copied-peer tests use the fixed procedure,
   since normal commands obtain fresh identities automatically. For native
   I/O regression, use public EL0 read/write/SysEx and verifier/generator
   commands. Native setup frontends are retired; fixed procedures own direct I/O
   procedures; public IDs are not native handles. Preserve independent
   physical bidirectional MIDI capture.
8. Verify automatic MIDI attachment after `midi auto on`, ordinary USB
   enumeration/lifecycle and deferred requests, MSI/polling, UART and watchdog
   behavior. Run existing memory/system/USB/MIDI observation and IPC
   diagnostics under their documented EMPTY/quiescent/exclusive conditions.
   Diagnostic firmware retains native provisioning/status/history setup;
   console firmware directs those ordinary operations to EL0. No additional
   acceptance application or firmware selection is required.

Record native open/close microseconds printed by commands and inspection
microseconds in resource output. These exclude UART and outer controlled
copies, and do not imply a hard bound. Measure serial round-trip response
separately. For cleanup, retain the exit/handover transcript and context
reclamation observations; a sampled interval includes foreground and UART
sampling delays. No dedicated per-resource cleanup-duration IPC is supplied.
Log active MIDI input overflow/output backlog/loss observations where
ownership permits; closing output permission must not retract accepted
output or establish DMA quiescence. Document unsafe or unavailable failure
injection rather than bypassing ownership. Native fixture clock readings
verify timing accounting, not Pi performance. SysEx death-cleanup, public
I/O and physical delivery through the new resource interface are outside
this acceptance boundary.

See [public MIDI I/O](midi-io.md) for owner-scoped events, short output,
fixed SysEx sessions, partial acceptance and application-independent native
claim reclamation. Public resource and session IDs never expose native
handles. Target execution and external MIDI delivery require physical
acceptance; host fixtures model context or USB edges.

## Page-aligned RAM boundary acceptance

Run `python3 tools/kernel_ram_test.py` after installing the cross compiler.
It reuses the checked application fixture and production upper/user mapper,
structural auditor and page allocator. Only CPU pointer/PA binding and
register activation are modeled. The procedure covers the exact four-bank
EEPROM map, aligned banks, leading/trailing boundaries, single-block banks,
multiple fragments sharing a block, adjacent union coverage, holes inside
the protected prefix, maximum bank count, malformed/out-of-range geometry,
insufficient registered capacity and conflicting registrations. Deliberate
wrong-address/attribute/permission/extra-hole leaves must fail the auditor.
Every page of the reported final partial block is compared with inventory
coverage. Allocator claims include each bank's last page, rejection of the
first page beyond bank 0, and unchanged firmware/kernel exclusions. The
same fixture runs existing EL0 mapping/admission/controlled-copy tests.

Clean-build both selections, validate each with `userspace-check`, and keep
the exact image selected for hardware boot. No change to GPU memory split,
EEPROM, DTB or firmware configuration is required by the mapping fix.

On the Raspberry Pi 4B, repeat this procedure for both microSD and TFTP
boot with the updated EEPROM. Use identical image bytes for both paths;
retain the boot log and identify the boot source and firmware version.

1. Require physical inventory, MMU and allocator initialization to complete.
   A fatal error now distinguishes invalid RAM geometry, table capacity,
   registration/bootstrap state, construction/coverage or structural
   validation. Do not treat a build as proof of successful activation.
2. With both contexts EMPTY, run the fixed `mapping` procedure, the fixed `user-copy` procedure, the fixed `syscall` procedure,
   the fixed `ipc` procedure, the fixed `ipc-integration` procedure, the fixed `el1-svc` and `watchdog` procedures. Require PASS
   and zero unexpected faults. the fixed `mapping` procedure must show PA `0x3b2ff000` as
   RAM/PASS and PA `0x3b300000` as absent/PASS, plus the other bank
   boundaries. For the four-bank map and an image ending below 4 MiB,
   expect 13 active upper tables: 10 base, 2 protected, 1 RAM boundary.
   It probes translation, not the contents of inaccessible addresses.
3. Select development `page`, `page-run`, `dma-owner`, `dma-cache` and
   `dma-edge` procedures in separate boots.
   Require successful allocation/free and unchanged accounting after each
   bounded test; reservations, including early table storage, remain
   excluded. These DMA self-tests do not prove physical USB DMA completion.
4. Launch `terminal console 0 memory-observe audit-control`. Run `memory`,
   `fdt memory`, `physmem`, `page` and `kmap`; confirm the four exact bank
   ranges and 8,051 MiB / 2,061,056 described RAM pages before exclusions.
   Run `kmap audit start`, exercise application commands, then
   `kmap audit status` and `kmap audit stop`. Require zero audit failures.
   Check active counts separately from statically reserved table capacity.
   Exit, reset context 0 and launch a fresh instance to check normal reuse.
5. Boot the diagnostic selection too and run `el0ctx application start 0`,
   resume its expected yielded steps with `el0ctx resume 0`, inspect retained
   completion and reset after cleanup. Retain the ordinary fault/alias/peer
   and watchdog acceptance procedures; no protection should be relaxed.
6. On the console selection, verify normal USB enumeration/attachment,
   existing deferred lifecycle requests, polling/MSI observations, and
   externally captured MIDI IN, short output and SysEx using the documented
   [MIDI procedure](midi-testing.md).
   Require unchanged USB ownership/loss accounting and no new faults during
   traffic. Local queue acceptance is separate from external reception.

The pre-FDT assembly map is provisional and unchanged. Final-map audits
apply after discovery and TTBR1 replacement. Host tests do not establish
hardware RAM access, translation-register sequencing, cache coherence,
physical DMA completion, USB/MIDI delivery or masked-audit latency. Record
those target results separately for SD and network boot.

## Application-owned MIDI policy checks

Run `python3 tools/midi_work_test.py` for the fixed public-client/native
queue procedure. It exercises readiness authority and whole-device/retired
start checks, exact patterns and cyclic counts, manual/automatic bounds,
mismatches/extras/missing events, explicit identities, pacing, pressure,
unknown acceptance, time failure, frozen results and actual presentation
continuations. It uses production MIDI ownership/queues and public MIDI/time
handlers and clients; USB/clock/CPU/UART edges are modeled. The existing
capacity/lifetime/watchdog fixture verifies full private backing scrubbing
and trusted native cleanup, independently of application policy.

Build/image-check diagnostic and console selections. Confirm console
kernel inputs and ELF contain no native verifier/generator, native port
handle/session array or duplicate open/close frontend. Native setup frontends are removed; fixed development procedures supply
their own trusted transport admission and teardown. The application
ELF must contain the policy and use only approved public dependencies.
Follow the exact [physical sequence](midi-testing.md) under "EL0 verifier
and generator physical acceptance", including long observations during
bidirectional traffic. Record local acceptance, completion, external
reception, work timing and console latency separately. No host fixture
establishes target timing or external delivery.

The RAM fixture also mutates every active upper/user descriptor word at
validity, permission, physical-address and execute-never bit positions.
Each mutation must fail the complete audit. Valid map/permission changes
with unchanged descriptors must also fail, establishing fresh derivation
rather than cached validation. This covers the chunked audit implementation
without changing the existing application/IPC validation boundaries.


## Automatic console acceptance

Host checks exercise real kernel lifecycle, resource, grant, terminal and
supervisor implementations, with CPU/timer/UART/hardware edges modeled:

```sh
python3 tools/application_capacity_test.py
python3 tools/console_restart_test.py
python3 tools/system_information_test.py
python3 tools/policy_test.py
python3 tools/development_test.py
python3 tools/midi_work_test.py
```

The capacity fixture includes admission rejection, each required grant
failure with a live peer, native cleanup pressure, uncertain SysEx abort,
accepted-output preservation, unsafe reset rejection, terminal timeout,
exact-instance cancellation, signed completion, watchdog IRQ and fault
retention, pacing and both recovery cutoffs. Input checks run actual EL0
main/editor and dispatcher with modeled transport. Protocol checks cover
full-width expected identity, restricted raw evidence, malformed lengths,
reply guards, signed status and stale/absent results. These are not target
execution or hardware failure-injection results.

On the physical Raspberry Pi 4B, retain UART logs and run:

1. Build `make APP=console FIRMWARE=production`, install `kernel8.img`,
   cold boot, then warm reboot. Require ordinary boot messages and the EL0
   banner and prompt without a launch command or extra Enter. `context`
   must report 0. `supervisor status` must show automatic
   RUNNING (phase EXECUTE), required/assigned 0xff/0xff, no degradation and a nonzero instance.
   `supervisor previous` initially reports no previous outcome.
2. Test `usb auto status`, `midi auto status`, `pci msi mode`, `memory`,
   `irq status`, `kmap audit status`, `usb requests` and `midi port list`.
   Verify authorized control using `usb auto off`, `usb auto on`,
   `kmap audit start`, `uptime`, `kmap audit stop`. Check success and policy
   observation separately; enabling USB is not enumeration completion.
   Do not alter MSI on active hardware solely to prove the grant.
3. Wait at least one second, then `exit`. Require a new EL0 banner after
   safe cleanup, with no EL1 recovery prompt. Inspect
   `supervisor status`/`supervisor previous`: new current instance, old
   retained instance, COMPLETED, signed status 0, one replacement and zero
   unexpected events. Repeat after a second with Ctrl-D and then `restart`:
   the latter must retain RESTART and signed 64. Policies persist; grants
   refer to the new instance. Rapid short-lived instances intentionally
   trigger the separate short-run cutoff.
4. Send an old partial line followed by a delimiter around restart.
   Queued old-epoch bytes must be discarded by terminal handover. Bytes
   arriving after the new epoch are new input, including delayed old tails.
   There is no additional application delimiter guard. Test split CRLF.
   Send continuous
   UART input around exit/handover for over five seconds. If no hardware
   empty observation is possible, require one retained degraded notice,
   no further admission and no EL1 prompt; stop input and confirm that late
   cleanup does not restart automation. An input stream with gaps may
   legitimately complete the handover. Record elapsed times and RX
   discards/overruns rather than assuming the terminal imposed continuity.
5. With the supported adapter attached, `midi port list`, open the listed
   IN and OUT IDs, then restart while they are open. Old public resources
   and SysEx sessions must not appear in the new instance; definitions and
   global automatic attachment policy can remain. Reopen explicitly.
   For OUT ID 2, repeat with `midi port sysex begin 2`,
   `midi port sysex write 2 00 01 02`, then `restart` while the session is
   open. Use the actual listed OUT ID if different. See
   [MIDI I/O](midi-io.md). Confirm cancellation/cleanup evidence, no unsafe
   reuse and preserved accepted output. Physical pending ownership is not
   guaranteed to occur on demand; synthetic pressure coverage is separate.
6. Run the full sustained receive, paced output and concurrent sequence in
   [MIDI testing](midi-testing.md), from this automatically started console.
   Require receive PASS with exact counts/no loss and record generator
   local acceptance, external capture and timing separately. Never infer
   physical delivery from an accepted count. The accepted comparison was
   600/600 receive PASS, approximately 72.273/s generator-only and 53.8/s
   during mixed traffic at a requested 100/s; these are observations,
   not a promised rate or new results for this image.
7. Build and boot `APP=console FIRMWARE=development
   DIAG=foreground-profile`. No manual console launch is needed. Repeat
   generator-only and bidirectional work in separate boots. After the
   default 30-second window, use `restart` to obtain the frozen trusted
   rows during KERNEL ownership. Compare nested rows with the accepted
   means: full audit 33 us, resume/trap 174 us, USB/MIDI 131--137 us,
   reclamation 103 us and console session 389 us. APPLICATION idle-delay
   calls must remain zero. Retain counts/maxima, workload results and
   capture timing. Investigate a material regression; do not disable audits
   or enlarge queues to obtain a pass.
8. Build/boot the three separate fixed development selections
   `console-fault`, `console-watchdog`, `console-completion`, all with
   `APP=console`. Require three attempts, retained fault or watchdog
   evidence where applicable, one cutoff notice and no editor prompt.
   Completion has signed 0, unexpected count 0 and short-run cutoff.
   The fault/watchdog selections stop on the third unexpected event.
   These prove their fixed paths only; they do not execute ordinary
   console commands or simulate every possible device failure.
9. Boot `APP=diagnostic FIRMWARE=development DIAG=ipc`: the selected
   procedure must run with its EMPTY-slot preconditions and no conflicting
   automatic console. Preserve procedure-specific PASS/FAIL output.
   For ungranted ordinary application controls, separately boot
   `APP=console FIRMWARE=development DIAG=none RECOVERY=on`, issue
   `terminal console 0`. `usb auto off`, `midi auto off`,
   `irq clear`, `kmap audit start` and raw restricted observations must
   deny authority. Manual exit returns only to this explicitly enabled
   recovery environment. Do not substitute this boot for production
   startup/recovery acceptance.

Deterministic admission/grant/reset failures and held native cleanup are
covered by host actual-path fixtures. They have no production crash or
failure-injection command. Hardware boot, DMA safety, continuous UART
behavior and comparative performance remain target acceptance obligations.
Existing fatal kernel invariant handling is preserved; host return-check
and mapping mutation tests cannot establish every physical fatal path.
