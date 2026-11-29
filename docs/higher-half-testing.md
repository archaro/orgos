# Kernel validation and Raspberry Pi acceptance

## Validation record

### Completed hardware acceptance

The following checks have been run on a physical Raspberry Pi 4b (8GB):

- Firmware load, boot, FDT relocation, MMU and allocator initialization,
  console startup, UART and advancing uptime.
- High kernel/foreground PCs, stack and vectors, physical translations,
  persistent TTBR1 and empty idle TTBR0; nested C/stack probes and SVC.
- Real EL1h IRQ observation, handler/EOI completion, preserved execution
  state and continued console operation.
- Serial EL0 calculation of 42, register preservation, privileged-register
  rejection, memory-isolation faults and intact canaries.
- Both independent EL0 contexts, alternating yields/exits, root and stack
  isolation, contained `fault`, `cross` and `alias` variants, and return
  to the high kernel with normal service continuing between resumptions.
- Memory/FDT/cache inspection, page and contiguous-run integrity,
  release/rejection/accounting tests, PCIe inspection and DMA translation.
- Existing `dma owner`, `dma cache` and `dma edge` diagnostics.
- USB enumeration, unplug/replug and re-enumeration, physical MIDI input
  and output, sustained foreground operation and repeated cold boots.

### Coverage limits and tests not performed by this procedure

- The EL0 IRQ observation sequence was included, but the report does not
  distinguish an actual `EL0 IRQ: PASS` capture from `NOT OBSERVED`.
  The procedure explicitly permits the latter as an outstanding timing
  observation. A real EL0 IRQ capture is therefore not separately verified
  by this record; no skipped test or failure is inferred from that gap.
- Targeted real high-address DMA integrity transfers, using direct
  `dma_alloc_at()` buffers and an independent USB fixture, were not part
  of this acceptance procedure. That fixture/path remains deferred.
  Passing ownership/cache/translation diagnostics and ordinary USB-MIDI
  traffic does not establish that separate result. The software DMA
  allocation ceiling remains 3 GiB.
- Exhaustive multi-adapter/multi-cable compatibility, arbitrary USB
  devices, general SuperSpeed support and multicore operation were not
  tested by this procedure.

### Completed build and host checks

The implementation checks comprise:

- Complete AArch64 rebuild (`make -B -j4`), without compiler warnings.
- Full `make check` suite, including existing USB/MIDI regressions and
  the new address, mapping/root, MMIO, FDT/reservation and handler/console
  tests. EL0 fixtures check high PC/FP/LR/SP continuation preservation.
- Whole-kernel ELF and raw-image audits, including `make audit`, and
  rejection of 31 deliberately corrupted artifacts.
- AddressSanitizer/UndefinedBehaviorSanitizer runs for the five new native
  test groups. LeakSanitizer was disabled because the execution environment
  uses ptrace; leak checking was not performed by these fixed-storage tests.
- `git diff --check`.

Host mocks and image audits do not themselves execute the Pi or establish
physical DMA, IRQ timing or MIDI delivery. Documentation edits do not
constitute a new hardware or host regression run.

## Repeatable acceptance procedure

Use a Pi 4B, the existing supported USB-MIDI adapter/peer and the UART
console at 115200 baud. Keep a serial log and the built image's checksum.
Diagnostic addresses depend on the linked image; compare relations and
printed translations rather than copying an earlier build's addresses.
The sections below describe commands and expected outcomes for repeating
the checks; they are not an additional execution log.

## Build and cold boot

```sh
make check
make
make audit
sha256sum kernel8.img
```

All host tests and whole-kernel ELF/image checks must pass. Install the
new `kernel8.img` using your usual SD-card procedure without replacing
firmware, DTB or configuration. Cold power-cycle the Pi. Require normal
startup, relocated FDT, physical inventory, allocator and the line:

```text
Initialising MMU... OK (high kernel; user-only TTBR0).
```

Require the existing PCIe/VL805/xHCI/internal-hub initialization and
`Console ready.`. A console after a reported USB startup failure is not
acceptance of preserved USB functionality.

## Kernel instructions, pointers, stack and vectors

Run these at the prompt:

```text
help
kmap
kmap runtime
kmap test
kmap code test
kmap fixed test
kmap stack
kmap stack test
svc
kmap vectors test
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
- Each execution/stack command prints
  `High kernel execution/stack test: PASS`, result
  `0x000000000000002A`, and three high C PCs/stacks with correct PAs.
  These spellings now exercise ordinary nested high C calls; none
  performs the retired low/high code or stack switch.
- `svc`: `EL1 SVC context test: PASS (x0-x30, SP, NZCV, DAIF)`.
- `kmap vectors test`: `High vector SVC test: PASS`; actual vector and
  high C handler PCs and handler SP/SP-16 translate to their expected
  physical backing.
- IRQ counts increase with fresh UART activity, overruns stay zero,
  uptime advances and the prompt continues to work.

To observe a real IRQ, type commands separately after each prompt:

```text
kmap vectors irq arm
uptime
kmap vectors irq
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

## Serial EL0 isolation

Run `el0` twice. Each run must print `EL0 execution test: PASS`, result
42, dedicated mappings OK, SVC round trip OK, expected privileged-register
fault, stack read OK, both intact canaries and zero mismatch masks.
The three memory fault results must be:

| Test | Result (verified) | ESR_EL1 |
| --- | --- | --- |
| Kernel data read | TRANSLATION FAULT | `0x92000007` |
| EL0 code write | PERMISSION FAULT | `0x9200004F` |
| EL0 stack execute | PERMISSION FAULT | `0x8200000F` |

FAR is the printed kernel canary PA, code canary VA and `0x800000000`,
respectively.

The kernel-data read produces a translation fault because TTBR0 does not
map that physical address. Exact site/status/FAR validation
still gates recovery. Follow both runs with `kmap runtime` and `svc`;
require the same valid high regime and empty idle lower root.

## Independent contexts and return continuations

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
ESR `0x92000007`, exact diagnostic PC, meaningful FAR matching the
kernel canary, peer PA or own PA respectively, correct address switching
and the relevant containment/cross-stack/physical-alias test PASS.
The faulting context cannot resume; reset reports EMPTY. Complete the
peer with 42 and zero mismatch masks, then repeat with IDs exchanged.
No fault may produce an ordinary kernel panic or resume at its bad PC.

Reset both contexts, run `el0`, `svc` and `kmap runtime` again.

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
pci dma test
dma owner
dma cache
dma edge
usb state
usb devices
usb topology detail
usb hubirq
irq
uptime
```

Require consistent physical RAM/reservations, relocated FDT and cache
configuration, all page/run integrity/release/accounting checks passing,
PCIe link/BAR/DMA aperture unchanged and `ALL TESTS PASSED` from the
PCIe translation and three DMA diagnostics. Page tests restore their
initial free count. CPU pointers are high; PA and PCIe bus outputs
retain physical/device meanings. DMA cache/ownership tests do not prove
actual device transfer or real high-address DMA integrity.

Use the existing [MIDI physical procedure](midi-testing.md) to send and
receive real messages in both directions. Verify delivery at the peer,
not merely queue acceptance. Keep MIDI flowing while repeating the
kernel/EL0 tests. Unplug/replug the supported USB-MIDI adapter, require
its normal retirement and re-enumeration under `usb devices`/topology,
then reopen the established MIDI path and repeat bidirectional traffic.
Old handles must not attach to the replacement generation.

Run normal foreground USB/MIDI service for at least ten minutes, with
periodic `kmap runtime`, `irq`, `uptime`, `el0`, page and DMA checks.
Require responsive console, advancing time/counters, no overruns, panic,
corrupt data, stuck ownership or changed high mappings. Repeat the cold
boot and core acceptance sequence at least three times.

Record observed PASS/FAIL and any unobserved EL0 IRQ separately. The
existing software DMA ceiling remains 3 GiB; targeted high-address DMA
integrity and the independent direct-buffer fixture remain deferred.
