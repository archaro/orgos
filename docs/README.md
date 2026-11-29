# OrgOS documentation

These guides describe the implementation in `src/`, its supported
interfaces and its validation limits. [The vision](vision.md) separates
planned application and operating-system work from implemented features.

## Current system

OrgOS boots core 0 of a Raspberry Pi 4B into a fixed higher-half AArch64
EL1 kernel. TTBR1 supplies kernel code, data, stacks and MMIO mappings.
TTBR0 selects an empty idle root or one of two static user-only diagnostic
roots. Exceptions and IRQ handlers execute high; owned user faults return
to a trusted high kernel continuation.

USB, MIDI and console services run as privileged C in a serial foreground
loop. The public MIDI API provides nonblocking logical ports and explicit
ownership. It does not expose a protected service to EL0. There is no
scheduler, general executable loader, IPC, driver isolation or multicore
execution. Touchscreen graphics, USB touch input and SD configuration
loading remain planned.

## Architecture and interfaces

- [Kernel loading, linking, bootstrap and normal execution](higher-half-kernel.md)
- [Address spaces, physical memory, MMIO and DMA](address-spaces.md)
- [Exception frames, dispatch, IRQs and return](exceptions.md)
- [Serial EL0 execution and isolation diagnostic](el0-testing.md)
- [Two cooperative EL0 contexts and private stacks](el0-contexts.md)
- [Application MIDI API and examples](midi-api.md)
- [USB-MIDI architecture, lifecycle and ownership](midi-architecture.md)

- [Console commands and diagnostic boundaries](console.md)

## Build and verification

Run from the repository root:

```sh
make check
make
make audit
```

The target build uses the AArch64 GNU toolchain and Python 3's standard
library. Native tests use a GNU17 C compiler; the high-symbol fixtures
require a 64-bit host. `Makefile` defines the actual compilation/linkage.
The image is statically linked, with no PIC/PIE or runtime relocation.

- [Native test inventory and image-audit tools](testing.md)
- [Kernel validation record and repeatable Pi procedure](higher-half-testing.md)
- [MIDI host coverage, receive verifier and physical procedure](midi-testing.md)

The user reports successful completion of the Pi acceptance procedure.
Host simulation, firmware self-tests, actual hardware observations and
unrecorded timing cases remain distinct in the validation guides.
Targeted high-address DMA integrity, exhaustive multi-device/cable
compatibility and general SuperSpeed enumeration are not established by
that acceptance run.
