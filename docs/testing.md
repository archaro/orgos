# Building and running OrgOS

Run GNU Make from the repository root. The default AArch64 cross-toolchain
prefix is `aarch64-linux-gnu-`; override `CROSS` if needed. Python 3.9 or
later and GNU Make 4.3 or later support image generation and validation.

```sh
make -j4
make userspace-check
```

Default `APP=console FIRMWARE=production` automatically starts the protected
console in context 0 after trusted initialization. Its banner goes directly
to the command prompt. `APP=diagnostic` selects the ordinary C syscall/echo
example without automatic admission. There is no privileged interactive
editor, launch command or recovery shell in either firmware environment.

## Build selections and products

```sh
make APP=diagnostic FIRMWARE=production profile
make APP=diagnostic FIRMWARE=production userspace-check
make APP=console FIRMWARE=production profile
make APP=console FIRMWARE=production userspace-check
make APP=diagnostic FIRMWARE=development DIAG=ipc profile
make APP=console FIRMWARE=development DIAG=foreground-profile profile
python3 tools/development_isolation_test.py
make APP=console FIRMWARE=production
```

Production products are under `obj/APP/`; development products use
`obj/development/APP/`. Kernel objects are in `kernel/`, application objects,
ELF, payload and checked metadata in `userspace/`. `profile` builds without
publishing. Normal builds atomically publish the selected bytes as
`kernel8.img`, even when switching to an older cached selection. Effective
commands/tool identities live in `commands/`; stamps and dependency files
rebuild affected consumers on configuration changes.

`make userspace-check` validates existing products without repairing them.
It checks capacities, LOAD permissions, dependencies, entry, padding and
explicit application input objects. `make clean` removes generated
products. Concurrent publishers and simultaneous builds of the same
selection are unsupported. Build failures do not publish an image.

`FIRMWARE=development DIAG=NAME` selects one named fixed procedure per
build/boot, with catalogue-specific numeric parameters. Production rejects
diagnostic selections. `RECOVERY` is retired and rejects if supplied,
including `RECOVERY=off`; it cannot enable a hidden shell. Development
`DIAG=none` performs no diagnostic or automatic console admission. Use
`foreground-profile` for the normal automatic console in development.
See the [procedure catalogue](development-diagnostics.md) for every
procedure's EMPTY-context, idle-root, service-claim, terminal and hardware
ownership requirements. Refusal or INCONCLUSIVE is not PASS.

## Automated mechanisms and absence checks

Run the relevant checks from the repository root:

```sh
python3 tools/console_restart_test.py
python3 tools/application_capacity_test.py
python3 tools/fdt_test.py
python3 tools/kernel_ram_test.py
python3 tools/memory_information_test.py
python3 tools/system_information_test.py
python3 tools/policy_test.py
python3 tools/usb_midi_observation_test.py
python3 tools/usb_requests_test.py
python3 tools/midi_resources_test.py
python3 tools/midi_io_test.py
python3 tools/midi_work_test.py
python3 tools/development_test.py
python3 tools/development_isolation_test.py
python3 tools/interpreter_absence_test.py
```

The FDT fixture executes production header admission, relocation and parsing
with modeled physical aliases. It checks the bundled DTB and generated trees,
complete structure termination, bounded names/values, depth and inventory
capacities, cell decoding, controller selection and cleared failure results.
Every prefix of representative blobs/structures is tested. Late properties,
malformed/duplicate cell counts, ambiguous PCIe controllers and unterminated
compatible lists are rejected. Per-node cell defaults and sibling property
ordering are checked. Empty properties remain distinct from absent ones.
The bundled DTB lacks firmware memory/address fixups; it is not a substitute
for the boot-time blob on the Pi. Add bounds/undefined-behavior sanitizers with
`FDT_TEST_FLAGS='-fsanitize=address,undefined -fno-sanitize-recover=all'`.

The capacity/lifetime fixture uses actual mapping, controlled-copy,
application admission, grant, resource, terminal, watchdog and supervisor
code. It exercises multi-page writable backing, malformed images/leaves,
padding/alias denial, transactional rejection, deterministic scrubbing,
signed completion, original fault/watchdog retention, exact new grants,
peer denial, pending/held native cleanup and SysEx cancellation under
pressure. Native accepted output is preserved. Admission/grant/reset
failure, competing claims, continuous RX, late cleanup, restart pacing and
both cutoffs are covered. In disabled/degraded operation, actual console
IPC denies unowned reads without consuming UART input or touching replies.

Input checks run actual application main/editor and dispatch with modeled
transport: immediate prompt, first-command delivery, split CRLF, empty
reads, READ failure and exit/restart/Ctrl-D READ-suffix abandonment. Service
checks exercise real handlers and typed codecs, including exact lengths,
canonical zeros, restricted architectural evidence, full-width instance
identity, signed status and malformed replies. MIDI work checks retain
pacing, bounded receive, concurrent work, backpressure and frozen results.
The USB observation suite executes the production MIDI receiver and packet
codec against modeled device identities and completed transfers. It checks
FIFO/staging boundaries, callback refusal, subscription replacement,
unclaimed discard, generation isolation and malformed transfer rejection.
History fixtures check non-consuming retention, operational fault accounting,
port bounds, sequences above 32 bits and full-width sequence exhaustion.
Lifecycle fixtures execute the production admission and executor code with
modeled controller outcomes: four round-robin owners, complete retirement,
original slot retention after detachment, failure at every operation,
peer preservation, enumeration barriers and prohibition of unsafe retries.
Hub-fault fixtures combine actual USB availability, request admission and
maintenance. They check rejected new work, queued UNAVAILABLE outcomes,
quiescence gating and preservation of completed/running ownership evidence.
Completion fixtures execute the actual waiter pool, command reserve,
duplicate/capacity rejection, slot/endpoint matching, stopped ring bounds
and retained late EP0 ownership. These tests perform no MMIO, cache or DMA
operations; hardware event acquisition remains a target test.
The same suite runs the existing endpoint/device fault procedures against
synthetic records. A separate fixture drives actual IN/OUT ring wrap, FIFO
pause/rearm, timeout/late completion, EP0 and hub-notification owners against
modeled MMIO/cache/DMA edges. Neither fixture establishes hardware ordering
or physical delivery.

The absence checker verifies deleted source/header paths, scans privileged
sources, inspects actual linker object inputs and unstripped ELF symbols,
and checks privileged allocated bytes separately from the exact embedded
application payload. Disassembly must show `ipc_console` as the only
caller of `uart_try_getc`. EL0 command/editor symbols and prompt strings
remain legitimate in the independently linked application. Output,
terminal, exception and supervisor symbols must remain in the kernel.
Development isolation checks additionally verify source selection, fixture
exclusion and the existing 16 MiB protected-image bounds in all four
firmware/application combinations. Stale unlinked objects or whole-image
string searches are not sufficient evidence on their own.

These host fixtures model CPU, UART, timer and USB hardware edges. They do
not establish physical boot, AArch64 ordering, interrupt delivery, DMA
retirement, external MIDI delivery or target latency. Existing mapping and
return-integrity checks remain enabled; no performance pass is inferred
from compilation or host timing.

## Automatic console acceptance

On the Raspberry Pi 4B, install the production `kernel8.img`. Use UART
115200 baud, eight data bits, no parity, one stop bit, no flow control and
local echo disabled. Retain complete UART logs and workload evidence.

1. Cold boot, then warm reboot. Require normal kernel/USB boot output and
   the EL0 banner/prompt without a launch command or extra Enter. Run
   `context`, `supervisor status`, `terminal status`, `el0ctx status 0`.
   Require context 0, a nonzero live instance, RUNNING, automatic mode,
   required/assigned grants `0xff/0xff`, and no degradation.
2. Test editing and parsing in EL0: `help`, `echo hello`, `context`, `uptime`,
   empty lines, whitespace, split CRLF, Backspace/DEL, Tab, unknown command,
   malformed arguments and a corrected/uncorrected overflow. Require
   application-local behavior, no forwarding and no privileged prompt.
   The line limit is 255 characters; arbitrary-rate paste is not lossless.
3. Exercise public observations: `memory`, `fdt memory`, `physmem`, `page`,
   `cache`, `irq status`, `kmap`, `pci`, `usb auto status`, `usb state`,
   `usb devices`, `usb requests`, `midi auto status`, `midi port list`.
   Compare memory accounting and kernel bounds with checked image metadata.
   Raw fields are authorized by an independent observation grant.
4. Test independent controls using `usb auto off`, `usb auto on`,
   `kmap audit start`, `uptime`, `kmap audit stop`. Check result and observed
   policy separately. USB enabling requests reconsideration, not hardware
   success. Do not change MSI merely to prove authorization on active
   hardware. Ungranted-peer denial and all eight required-grant failures
   are covered by actual-path host fixtures without a manual shell.
5. After at least one second, `exit`; require authoritative reclamation,
   paced fresh-instance admission and a new immediate prompt. Inspect
   `supervisor previous`: old instance, COMPLETED and signed 0. Repeat
   with Ctrl-D and `restart`; restart must retain RESTART and signed 64.
   Require new instances and grants, persistent subsystem policies, no
   inherited application resource state and no EL1 recovery environment.
6. Test UART around termination and handover. Queued old-epoch bytes must
   be discarded; split CRLF remains normal application behavior. Input
   arriving after the new receive boundary is new input, including delayed
   old tails; there is no extra application delimiter guard. Continuous
   input may prevent an empty hardware observation. If held over five
   seconds, require a retained timeout notice and no unsafe replacement.
   Stop input: late cleanup must not resume degraded automation. A stream
   with gaps can legitimately hand over; record discards/overruns/timing.
7. Open the listed MIDI IN/OUT ports, record exact public IDs, then
   `restart`. Require old owner resources reclaimed and new opens explicit;
   logical definitions/global policies may persist. For OUT ID 2, repeat
   with `midi port sysex begin 2`, `midi port sysex write 2 00 01 02`, then
   restart with the session open. Substitute the actual OUT ID. Observe
   cancellation/cleanup and external output separately. Physical pending
   ownership cannot be forced merely by issuing these commands; synthetic
   held-close/queue-pressure coverage remains separate.
8. Repeat ordinary USB enumeration, disconnect/reconnect, deferred hardware
   requests and lifecycle observations using
   [USB requests](usb-hardware-requests.md) and
   [USB/MIDI observations](usb-midi-observations.md). Preserve exact
   connection/generation/request identities, stale-result rejection,
   acknowledgement and measured submission/owner/inspection timings.
   Do not treat accepted requests as successful hardware operations.
9. Run sustained receive, paced output and concurrent bidirectional work
   using the exact [MIDI physical sequence](midi-testing.md). Require
   receive PASS with exact count/no loss. Record local output acceptance,
   USB completion and independent HORACE/capture receipt separately.
   Use a controlled receiver for SysEx; never send arbitrary payloads to
   an instrument with unknown commands.

## Fixed failure and diagnostic acceptance

Each following command is a separate host build and target boot, not a
console command. Restore production firmware after diagnostic acceptance.

```sh
make APP=console FIRMWARE=development DIAG=console-fault
make APP=console FIRMWARE=development DIAG=console-watchdog
make APP=console FIRMWARE=development DIAG=console-completion
make APP=diagnostic FIRMWARE=development DIAG=ipc
make APP=diagnostic FIRMWARE=development DIAG=ipc-integration
```

The fixed supervisor probes use actual admission/grants/terminal paths.
Require three attempts and one cutoff notice. Fault/watchdog probes retain
original applicable evidence and stop at the third unexpected termination.
Immediate EXIT-zero has signed 0, unexpected count 0 and short-run cutoff.
There must be no fourth admission or privileged prompt. After cutoff, send
`help`, `uptime`, former launch/reset command text and arbitrary lines.
They must not invoke privileged execution or alter supervisor recovery.
USB/MIDI/IRQ servicing must remain safe. No production crash/stall command
exists. Host failures cover deterministic setup refusal and held cleanup.

Architecture procedures retain their original catalogue contracts. Run
`contexts`, `context-fault`, `context-cross`, `context-alias`, `mapping`,
`user-copy`, `syscall` and `watchdog` as relevant in separate builds/boots.
Require exact original fault/timeout sites, independent peer progress,
permission/alias checks and cleanup; FINISHED alone is not PASS. IPC and
integration procedures must run without conflicting automatic admission.
The ordinary diagnostic app is exercised by fixed integration procedures,
not interactive stepping.

For a no-owner environment, boot development `DIAG=none`; send former
command text and arbitrary input. Require no command results or privileged
prompt. The linked absence check and actual unowned IPC denial establish
more than silence alone. Trusted boot and fixed diagnostic output must
remain visible independently of application execution. Panic/exception
output semantics are unchanged; no production panic-injection command is
added. Do not claim a physical fatal-path test unless one was actually run.

USB/DMA/MSI and raw transport procedures remain catalogued individually.
Preserve their exclusive hardware ownership, discovery deadlines, pinned
slot/generation, retirement and uncertain-outcome contracts. Exact DMA
admission may refuse a reserved/unavailable PA; refusal is not PASS. Do not
substitute arbitrary addresses. Native modeled failures cannot prove a
particular physical failure was induced.

## Foreground comparison

```sh
make APP=console FIRMWARE=development DIAG=foreground-profile
```

Boot and run generator-only, then in a separate boot bidirectional work.
The console starts automatically. After the default 30-second window, use
`restart` to print frozen trusted rows during KERNEL ownership. Preserve
calls, totals, maxima, means and workload/capture results. Nested rows
overlap and must not be summed. The former EL1-poll row is removed because
there is no poll hook or consumer; all remaining measured stages remain.
APPLICATION idle-delay calls must be zero.

Previously accepted representative means were full MMU audit 33 us,
resume/trap 174 us, USB/MIDI 131--137 us, reclamation 103 us and console
session 389 us. Previous sustained receive was 600/600 PASS, with observed
output approximately 72.273/s generator-only and 53.8/s during mixed work
at requested 100/s. These are prior observations, not new measurements or
a promised rate. Compare equivalent traffic and record hardware conditions.
Investigate material regression without disabling checks or enlarging
queues to hide it. Synchronous EL1 hardware waits remain latency debt.
