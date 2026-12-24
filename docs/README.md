# OrgOS documentation

These guides describe the implementation in `src/`, its supported
interfaces and its validation limits. [The vision](vision.md) separates
planned application and operating-system work from implemented features.

## Current system

OrgOS boots core 0 of a Raspberry Pi 4B into a fixed higher-half AArch64
EL1 kernel. TTBR1 supplies kernel code, data, stacks and MMIO mappings.
TTBR0 selects an empty idle root or one of two static user-only context
roots for diagnostic or application execution. Exceptions and IRQ handlers
execute high; owned user faults return to a trusted high kernel continuation.

USB, MIDI and console services run as privileged C in a serial foreground
loop. The public MIDI API provides nonblocking logical ports and explicit
ownership. It does not expose a protected service to EL0. Two cooperative
EL0 contexts can make foreground system calls and bounded, copied IPC
requests to static kernel-owned echo, raw console, time and USB endpoints.
Applications own interpretation and presentation; reusable clients encode
structured requests and decode scalar service results. Time and USB status
need no terminal grant; USB policy changes require independent authority
bound to a live application instance. Normal EXIT retains completion status
and ends usable authority without restoring global USB policy. Drivers and
endpoints execute at EL1; there are no protected service processes or
general EL0-to-EL0 IPC. The independently linked interactive EL0 console
has application-owned ASCII editing and local help, echo, context, uptime,
USB status/policy and exit commands. The default console starts
automatically with explicit instance-bound grants. Fresh-instance recovery
consumes native cleanup and terminal epochs; failure never exposes an EL1
editor. The privileged interpreter, parser, editor and command adapters
are removed from both firmware environments. There is no scheduler,
preemption, general executable
loader, dynamic endpoint registration, capability system, driver isolation
or multicore execution. Touchscreen graphics, USB touch input and SD
configuration loading remain planned.

## Architecture and interfaces

- [Kernel loading, linking, bootstrap and normal
execution](higher-half-kernel.md)
- [Address spaces, physical memory, MMIO and DMA](address-spaces.md)
- [Protected physical image capacity](protected-image.md)
- [Exception frames, dispatch, IRQs and return](exceptions.md)
- [Serial EL0 execution and isolation diagnostic](el0-testing.md)
- [Two cooperative EL0 contexts and private stacks](el0-contexts.md)
- [Controlled user-memory access](user-memory.md)
- [Memory information service and observations](memory-information.md)
- [System information, architectural observation and control](system-information.md)
- [EL0 system-call ABI and foreground dispatch](syscalls.md)
- [Bounded copied IPC and static EL1 endpoints](ipc.md)
- [EL0 IPC client integration and isolation](ipc-integration.md)
- [Independent userspace application images](userspace-images.md)
- [Ordinary C application startup](application-startup.md)
- [Application-facing runtime interfaces](application-runtime.md)
- [Freestanding headers, memory and formatting](freestanding-support.md)
- [Trusted image-aware context admission](application-admission.md)
- [Normal application termination](application-termination.md)
- [Authorized subsystem policy](subsystem-policy.md)
- [USB and lower MIDI observation services](usb-midi-observations.md)
- [Application MIDI API and examples](midi-api.md)
- [USB-MIDI architecture, lifecycle and ownership](midi-architecture.md)

- [Console commands and diagnostic boundaries](console.md)
- [Trusted terminal ownership and input recovery](terminal.md)
- [Automatic console startup and recovery](console-supervisor.md)

The [console migration plan](console-migration-plan.md) describes the
approved remaining packages, architectural constraints and acceptance
boundaries. It distinguishes planned services from implemented interfaces.

## Build and operation

Run from the repository root:

```sh
make
```

The target build uses GNU Make and the AArch64 GNU toolchain; `CROSS`
overrides the default `aarch64-linux-gnu-` prefix. `Makefile` defines the
compilation/linkage. The image is statically linked, with no PIC/PIE or
runtime relocation. `make userspace` separately builds a checked application
image. The normal `APP=console` build embeds it and automatically starts
context 0 after trusted initialization. `exit`, Ctrl-D and `restart` lead
to a fresh instance after authoritative cleanup. `APP=diagnostic` embeds
the ordinary example without automatic admission. Fixed development
procedures retain their own execution contracts. See
[console supervision](console-supervisor.md) and
[console operation](testing.md#automatic-console-acceptance).
On-device diagnostics exercise the current execution, IPC, memory and
lifecycle interfaces.

- [Building and running](testing.md)
- [Console diagnostics](console.md)
- [MIDI diagnostic commands](midi-testing.md)

The command guides describe implemented behaviour, ownership and side
effects. A successful build establishes compilation and linkage, not
physical device operation.

[Deferred USB hardware requests](usb-hardware-requests.md) defines the
independent `usb-hardware` grant, per-port retained request facility,
endpoint-4 wire protocol and foreground ownership/latency limits.

[Public MIDI resources](midi-resources.md) describes protected definition
provisioning, independent grants, per-instance opens, retained native
identity and application reclamation, with reusable EL0 client interfaces.
