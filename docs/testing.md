# Tests and image-audit tools

`Makefile` is authoritative for compilation and linkage. Tests exercise
current production C or inspect the linked kernel image. No copy of a
retired kernel controller is compiled as a substitute for current code.

## Running the checks

Run from the repository root:

```sh
make check
make
make audit
```

`make check` builds and runs 24 native executables and compiles the public
MIDI API fixture. It does not need the cross-toolchain or a Pi. The host
compiler defaults to `cc`, GNU17, `-Wall -Wextra -Werror -O2`; override
`HOSTCC` and `HOSTCFLAGS` when necessary. Numerical high-symbol fixtures
require a 64-bit host. The DMA fixture maps distinct CPU backing at a
fixed native address and reports failure if the host cannot provide it.

`make` builds the AArch64 image using `CROSS` (default
`aarch64-linux-gnu-`) and Python 3's standard library. `make audit` checks
the current image even if it is already up to date. A fresh image build
also performs its own audits before accepting `kernel8.img`.

## Native kernel and memory coverage

- [`mmu_tables_test.c`](../tests/mmu_tables_test.c): descriptor encodings,
  independent registered CPU/physical table storage, page/block inspection,
  lower and canonical upper geometry, boundary/overflow rejection,
  failure atomicity and sealed/active mutation rejection.
- [`kernel_map_test.c`](../tests/kernel_map_test.c): actual fixed kernel,
  empty idle and user-only mapping policy; RAM/Device permissions, private
  stacks, invalid physical inventory, descriptor mutations, root ownership,
  DAIF preservation, preflight rejection and fatal post-write mismatch.
- [`kernel_address_test.c`](../tests/kernel_address_test.c): checked RAM
  and Device numeric conversions, reverse-conversion admission and bounds.
- [`kernel_mmio_test.c`](../tests/kernel_mmio_test.c): actual word/halfword
  MMIO helpers access distinct CPU Device backing. Numeric conversion
  validation belongs to `kernel_address_test`, not this mock boundary.
- [`kernel_fdt_test.c`](../tests/kernel_fdt_test.c): FDT parsing and private
  relocation with distinct CPU/PA backing, malformed firmware pointers
  and complete physical-image reservations through production `physmem.c`.
- [`console_system_test.c`](../tests/console_system_test.c): actual memory
  console parsing/formatting, PA/VA provenance and physical inventory
  labels; firmware/FDT state is mocked and numeric conversion is real.
- [`page_test.c`](../tests/page_test.c): page/run allocation, exact claims,
  high PAs, bank edges, exhaustion, reservations, release and accounting.
- [`dma_test.c`](../tests/dma_test.c): real DMA allocation/ownership logic
  with distinct CPU VA, PA and bus values, rounded extents, allocation
  rejection/rollback and direction/cache-operation selection. Allocator,
  PCIe and cache hardware boundaries are mocked.
- [`pcie_test.c`](../tests/pcie_test.c): production PCIe startup, register
  sequencing/widths, BAR mapping, DMA aperture/bus conversion and MSI
  capabilities with deterministic register and timer mocks.

## Exceptions, IRQs and user contexts

- [`exception_dispatch_test.c`](../tests/exception_dispatch_test.c): exact
  EL1 SVC authorization, preserved frame and rejection of other vectors,
  exception classes, modes, immediates and return sites. EL0 owners are
  stubbed to isolate the fallback dispatcher contract.
- [`irq_test.c`](../tests/irq_test.c): production IRQ dispatcher, spurious
  tokens, UART delivery, software/hardware MSI evidence, timestamp and
  counter publication, quiesce/disable before EOI, complete IAR token
  preservation and fatal unknown sources. GIC/device/time I/O is mocked.
- [`kernel_status_test.c`](../tests/kernel_status_test.c): current high
  handler observers, frame/regime/translation rejection, owned user SPs,
  nested C probe and `kmap`/`svc`/`irq` dispatch. IRQ dispatch and hardware
  observations are mocked here; `irq_test` owns dispatcher coverage.
- [`el0_test.c`](../tests/el0_test.c): serial EL0 diagnostic state machine,
  exact recoverable sites/syndromes/FAR, malformed and unexpected traps,
  canaries, mapping admission and trusted high kernel continuation.
- [`el0_context_test.c`](../tests/el0_context_test.c): two context lifecycles,
  alternating yields/exits, register and stack preservation, actual user
  map/root-selector C, owned fault containment, peer isolation and console
  commands. The instruction execution and privileged hardware are modeled.

The EL0 harnesses share `kernel_address_model.c` for their synthetic
linker symbols. It is linked only where required and does not validate
production numeric conversions. `el0_context_mmu_fixture.h` and
`el0_context_symbols.S` provide the context model's tables and symbols.

## MIDI, USB and console coverage

The [MIDI testing guide](midi-testing.md) describes detailed scenarios and
hardware boundaries for these complementary tests:

- `midi_api_compile_test.c`: application header/API compilation only.
- `midi_ports_test.c`: registry key validation, aliases and binding policy.
- `midi_port_io_test.c`: public handle/session operations, ownership,
  retirement, lifecycle, loss recovery and independent directions.
- `midi_output_test.c`: encoder/decoder, FIFO, SysEx claims, partial
  acceptance, batching, completions and uncertainty/loss accounting.
- `midi_stream_bridge_test.c`: byte parser and per-cable bridge semantics.
- `usb_midi_rx_test.c`: receiver ownership/policy, packet-to-event pipeline,
  three-cable integration and overflow isolation.
- `usb_midi_config_test.c`: supported configuration descriptor parsing
  and malformed descriptor rejection.
- `usb_hub_change_test.c`: production USB lifecycle and enumeration logic
  with mocked hub, slot, endpoint and control-transfer boundaries.
- `midi_verify_test.c`: console receive verifier commands, bounded service,
  exact counts, mismatch/terminal outcomes and event formatting.
- `console_dma_test.c`: DMA diagnostic command syntax, direction labels,
  failure reporting and ownership/accounting safeguards with mock buffers.
- `console_pci_test.c`: read-only inspection and mutating-command guards
  while MSI is active, retired/malformed command rejection and the complete
  software MSI test setup, with mocked hardware.

Tests sharing a production component are retained when they assert a
separate contract: descriptor mechanics versus mapping policy, registry
rules versus capability I/O, parser rules versus receiver integration,
and diagnostic reporting versus driver ownership. Shared linkage alone
does not establish duplicate coverage.

## ELF and raw-image audit

[`tools/check_kernel.py`](../tools/check_kernel.py) is the image auditor.
It checks firmware entry, the one-way bootstrap, exact VMA/LMA and raw
physical layout, canonical high sections, ELF LOAD ownership/permissions,
W^X, initialized pointers/canaries, BSS/stack reservations, vector/handler
placement, branch regions and resolved static linkage. It uses the
cross-toolchain's objdump; it does not execute target instructions.

[`kernel_image_test.py`](../tests/kernel_image_test.py) tests that auditor
against 31 deliberately corrupted copies of the actual artifact. Its
accepted baseline ensures failures are attributable to the mutations.
The auditor and its rejection tests cover different contracts; both run
from the image build and explicit `make audit`.

No historical island, fixed-component, service-bridge or temporary
root/vector/stack-switch auditor is part of the current toolset.

## Evidence boundaries

Native tests do not execute ERET, privileged registers, cache instructions
or physical DMA. Host success does not establish Pi boot, real IRQ timing,
USB compatibility or MIDI delivery. The [kernel hardware record and
procedure](higher-half-testing.md) and [MIDI procedure](midi-testing.md)
describe actual hardware coverage and remaining gaps. Target-only
synthetic console diagnostics are separate from `make check`.
