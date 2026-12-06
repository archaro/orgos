# Building and running OrgOS

Run GNU Make from the repository root. The AArch64 GNU toolchain prefix is
`aarch64-linux-gnu-`; override CROSS for another installation. Python 3.9
or later and GNU Make 4.3 or later are required for image validation and
grouped artifact generation.

## Application selection

```sh
make -j4 APP=acceptance all userspace
make APP=acceptance userspace-check
```

Acceptance is the default development application. It supplies the kernel
and application diagnostics. Runtime_test is the ordinary C runtime
application:

```sh
make -j4 APP=runtime_test all userspace
make APP=runtime_test userspace-check
```

Each selection embeds exactly one application. Its kernel objects,
userspace objects, dependencies, generated metadata, ELF and firmware live
under `obj/<application>/`. The selected image is atomically published as
`kernel8.img`. Confirm `Embedded application: <name>` after installing it.

To return to normal development firmware:

```sh
make APP=acceptance
```

## Build products and validation

`make userspace` independently compiles and links the selected application.
`make userspace-check` validates its current products without regenerating
missing or invalid files. Kernel builds require the checked payload.
The checker enforces the selected entry, executable content, LOAD permissions,
fixed capacities, dependency boundaries and explicit object inputs. It
rejects unresolved/dynamic dependencies and unapproved source/header inputs.

Compiler warnings, C layout assertions and linker bounds are enabled.
Effective compile, assembler, preprocessor, link and objcopy commands are
tracked with tool identity under `obj/<application>/commands/`. Changed
commands rebuild their consumers; identical command records preserve
artifact timestamps. Dependency files track source and header changes.

`make clean` removes generated application trees and published firmware.
It does not change source or boot configuration. A failed build does not
publish a replacement image; check build success before installing firmware.

## Concurrent builds

Separate selections can build isolated profile images concurrently:

```sh
make -j4 APP=acceptance profile
make -j4 APP=runtime_test profile
```

The profile target does not publish the shared top-level image. Select one
application with a normal make invocation to publish it. Concurrent builds
of the same selection, or concurrent top-level publishers, are unsupported.

## Focused UART simulation

Run `python3 tests/uart_test.py` with a native C compiler (`CC`, default
`cc`). It compiles the production UART source in a temporary directory,
substituting MMIO, IRQ mask helpers and architectural barriers at build
time. Coverage includes ring capacity/order/wrap/drop, controlled producer
interleavings, raw TX attempts/backpressure, bounded discard and separate
accounting, including prior IRQ masks and counter wrap. There is no
production test switch. This does not establish target ordering or physical
UART behavior; inspect target instructions and run the Pi smoke check.

`python3 tests/terminal_test.py` runs the production terminal state machine,
editor and exchange coordinators with simulated UART/lifecycle observations.
It covers grant exclusion, stale identity/claims, bounded handover and
receive epochs, cancellation/reclamation, guard CR/LF behavior, borrowed
arguments and prompt suppression. It also exercises the context owner's
structural quiescence predicate. Synthetic state changes do not establish
actual EL0 EXIT/fault behavior or physical interrupt timing.

`python3 tests/console_ipc_test.py` reuses these small ownership fixtures
with the production console handler, endpoint table, transport and copy
implementation. It verifies exact attempt counts, every accepted prefix
through 256 bytes, raw data, full-width selectors, rejection precedence,
publication/peer guards and suffix retry. It also runs the actual raw C
workload with a native syscall substitute and fragmented/zero progress.
Context/UART observations are simulated; real trap/claim and application
resumption checks require `terminal ipc` on the Pi. `ipc test` additionally
checks denial precedence using genuine NOP claims and synthetic arguments.

`python3 tests/console_api_test.py` compiles the production public console
wrappers with a controlled IPC substitute. It observes every argument and
one call per invocation, including empty/full-width oversized operations,
and checks progress, signed errors, little-endian counts and malformed
successful replies. Errors supply no reply bytes to decode. The existing
console IPC harness also runs the API workload with these real wrappers,
substituted IPC, returning errors and fragmented/zero progress. Neither
native substitute establishes actual EL0 execution; `terminal api` supplies
the target acceptance path.

The existing terminal/IPC harnesses also exercise combined binary workload
logic, denial, lifecycle/reuse coordination and overlap gates with native
substitutes. `terminal_test.py` additionally compiles the real application
acceptance helper with the production syscall dispatcher, IPC transport,
endpoint table and controlled copies. Synthetic context/trap observations
exercise pending service, peer preservation, denied claims, checkpoint/EXIT
validation and fault rejection, including the sentinel BRK. It also runs
the real MIDI generator against controlled permission/backpressure states
to check run-specific cancellation and retained output accounting. These
are not actual protection faults, termination or physical MIDI evidence.
Shared terminal fixtures live in `tests/terminal_fixture.h`.
`python3 tests/terminal_host_tool_test.py` checks host framing, extra/truncated
bytes, immediate setup refusal reasons, MIDI hold/ACK and delimiter recovery
without a serial device or pyserial.

`tools/terminal_acceptance.py` is the external physical UART utility.
Install pyserial independently on the development host; no library source
is vendored or linked into OrgOS. It uses finite deadlines, exclusive new
capture files, raw 115200 8N1 without flow control, exact binary comparison
and automatic guarded/ordinary EL1 recovery. Close any other UART reader.
See the integrated [Pi/host procedure](higher-half-testing.md).

## Raspberry Pi operation

Copy the selected `kernel8.img` to the Pi boot partition and cold boot.
Require normal higher-half kernel and USB startup, the selected embedded
application identity and `Console ready.`. The [Pi guide](higher-half-testing.md)
provides command sequences. The [console reference](console.md) describes
individual commands, prerequisites, ownership and expected results.

A successful build establishes compilation, linkage and image validity.
Boot, interrupts, DMA and physical MIDI require operation on the Pi and an
external MIDI peer. Runtime loops are cooperative: diagnostics return
between bounded entries, but an EL0 program that never traps can prevent
foreground progress.
