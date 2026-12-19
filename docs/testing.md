# Building and running OrgOS

Run GNU Make from the repository root. The AArch64 toolchain prefix is
`aarch64-linux-gnu-`; override `CROSS` for another installation. Python 3.9
or later and GNU Make 4.3 or later are required for image validation and
artifact generation.

```sh
make -j4
make userspace-check
```

The default embedded application is `diagnostic`, an ordinary C example using
NOP, caller identification, echo IPC and normal EXIT. It is linked
independently from the kernel and does not start automatically at boot.
`APP=diagnostic` selects it explicitly. `APP=console` selects the
interactive EL0 console; all other application names reject. Validate both:

```sh
make APP=diagnostic
make APP=diagnostic userspace-check
make APP=console
make APP=console userspace-check
```

Paths below use `diagnostic`; console products use `obj/console/` instead.
Switching back to a cached selection republishes the selected bytes, even if
that image is older. Each selection embeds exactly one independent application.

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
higher-half kernel and USB startup, `Embedded application: diagnostic` and
`Console ready.`. Use 115200 baud, eight data bits, no parity, one stop bit
and no flow control on the UART terminal.

The [console reference](console.md) describes diagnostic commands and their
ownership requirements. Useful initial observations are:

```text
kmap
irq
terminal status
el0ctx status
usb devices
usb resources
```

`svc`, `el0`, `kmap test`, `usermem test`, `syscall test`,
`ipc test` and `ipc integration` inspect execution, mappings and ABI behavior
on the target. Respect each command's EMPTY-slot requirement and preserve
unrelated retained evidence. USB/MIDI synthetic self-tests are described in
[the MIDI diagnostic guide](midi-testing.md); physical MIDI delivery needs
an external peer.

In diagnostic firmware, inspect the ordinary application one bounded entry at a time:

```text
el0ctx application start 0
el0ctx resume 0
el0ctx resume 0
el0ctx resume 0
el0ctx resume 0
el0ctx status 0
```

The four entries perform NOP, GET_CONTEXT_ID, echo IPC and EXIT. Expect
EXITED with application status 0. Inspect the retained state before
`el0ctx reset 0`. A fault requires explicit reset before another admission.
Each resume returns to the ordinary foreground loop; there is no scheduler
or preemption of application code that never traps.

## Interactive console

Build `make APP=console` and copy the published `kernel8.img` to the Pi.
The boot banner identifies the embedded application. The console does not
start automatically. Disable local echo in the host serial terminal and use:

```text
terminal console [0|1] [usb-policy]
```

The context defaults to zero and must be EMPTY. The optional `usb-policy`
word grants that live instance permission to change automatic-enumeration
policy; ordinary launch provides read-only time and USB status access.
The same application image serves both forms of launch.

`exit` or Ctrl-D completes the application normally. Terminal reclamation
returns control to EL1 and requires Enter to clear the recovery guard.
Inspect retained state with `el0ctx status <id>` before explicitly resetting
that context for another launch. Completion and revocation do not restore
USB policy. The execution watchdog can regain control from a nontrapping
APPLICATION entry; it does not bound EL1 work or restart the application.

See the [console command reference](console.md),
[terminal ownership](terminal.md) and [public runtime](application-runtime.md)
for current syntax, authority and error behaviour.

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
After exit, press Enter at the recovery guard and inspect `el0ctx status 0`:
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
evidence. At EL1, with both contexts EMPTY, run `ipc test`: require memory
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
paths, and bare `page` prints usage. Retained `fdt`, `fdt dma`, `page test`,
`page runtest`, `kmap test` and other architecture diagnostics must retain
their documented results and execution contracts. Continue ordinary UART,
USB and MIDI activity while traversing inventories; require foreground
progress and no spurious execution watchdog timeout. Source inspection and
native verification do not establish hardware acceptance of frontend removal.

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
watchdog status
watchdog test 0
```

Require EL1 physical-timer delivery PASS, then involuntary interruption PASS.
The first part programs an actual one-millisecond CNTP interrupt at EL1;
the second enters an infinite, nontrapping EL0 workload using the production
APPLICATION execution path. Check budget ticks, observed IRQ interval,
deadline lateness and IRQ-to-foreground-C ticks. Convert with the reported
frequency; preserve the numerical output as acceptance evidence. A host
PASS, readable counter or configured PPI is insufficient evidence.

Allow normal terminal reclamation, then press Enter at the recovery guard:

```text
el0ctx status 0
irq
kmap
watchdog status
el0ctx reset 0
watchdog test 1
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

Run `syscall test`, `ipc test`, `ipc integration`, `usermem test`, `kmap test`,
the existing cooperative/serial EL0 diagnostics and contained-fault tests.
Require their usual PASS outcomes. Use `irq arm` with ordinary UART input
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
expiry/continuation intervals from `watchdog status` and the fixed procedure.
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
ipc test
syscall test
usermem test
kmap test
el0ctx status
terminal status
```

Require every diagnostic PASS, idle mapping restoration, no service claim,
both contexts EMPTY and unchanged terminal ownership. `ipc test` includes
trusted termination, immediate grant denial and direct replacement without
inherited authority; policy changes made by its existing SET cases remain
intentional. Test-owned contexts only may be reset by these procedures.

For the diagnostic selection, admit the application and perform its four
explicit resumes through status-zero EXIT. Require EXITED, TERMINATED and
COMPLETE before direct `el0ctx application start 0`; require a larger fresh
instance and no inherited grants. Inspect then reset. Run the existing
`el0ctx start 0 fault`, resume and status procedure: require FAULTED,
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
el0ctx status
kmap
kmap test
usermem test
el0ctx status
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
