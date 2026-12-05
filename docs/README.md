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
ownership. It does not expose a protected service to EL0. Two cooperative
EL0 contexts can make foreground system calls and bounded, copied IPC
requests to a static kernel-owned echo endpoint. Drivers and endpoints
execute at EL1; there are no protected service processes or general
EL0-to-EL0 IPC. There is no scheduler, preemption, general executable
loader, EL0 console, dynamic endpoint registration, capability system,
driver isolation or multicore execution. Touchscreen graphics, USB touch
input and SD configuration loading remain planned.

## Architecture and interfaces

- [Kernel loading, linking, bootstrap and normal
execution](higher-half-kernel.md)
- [Address spaces, physical memory, MMIO and DMA](address-spaces.md)
- [Protected image capacity and cross-boundary acceptance](protected-image.md)
- [Exception frames, dispatch, IRQs and return](exceptions.md)
- [Serial EL0 execution and isolation diagnostic](el0-testing.md)
- [Two cooperative EL0 contexts and private stacks](el0-contexts.md)
- [Controlled user-memory access](user-memory.md)
- [EL0 system-call ABI and foreground dispatch](syscalls.md)
- [Bounded copied IPC and static EL1 endpoints](ipc.md)
- [EL0 IPC client integration and isolation](ipc-integration.md)
- [Independent userspace application images](userspace-images.md)
- [Ordinary C application startup](application-startup.md)
- [Minimal runtime acceptance and evidence](runtime-acceptance.md)
- [Application-facing runtime interfaces](application-runtime.md)
- [Trusted image-aware context admission](application-admission.md)
- [Normal application termination and retained evidence](application-termination.md)
- [Application MIDI API and examples](midi-api.md)
- [USB-MIDI architecture, lifecycle and ownership](midi-architecture.md)

- [Console commands and diagnostic boundaries](console.md)

## Build and verification

Run from the repository root:

```sh
make
```

The target build uses GNU Make and the AArch64 GNU toolchain; `CROSS`
overrides the default `aarch64-linux-gnu-` prefix. `Makefile` defines the
compilation/linkage. The image is statically linked, with no PIC/PIE or
runtime relocation. `make userspace` separately builds a checked application
image; the normal kernel build embeds it and seals its mappings without
automatically starting it. A focused diagnostic tests trusted admission
and NOP suspension. Focused host tests check these contracts;
on-device diagnostics remain available.

- [Build and validation](testing.md)
- [Kernel diagnostics and Pi procedure](higher-half-testing.md)
- [MIDI receive verifier and physical procedure](midi-testing.md)

The validation guides describe commands and expected outcomes. A
successful build establishes compilation and linkage; physical hardware
checks establish device operation.
