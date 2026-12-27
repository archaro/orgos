# OrgOS documentation

These guides describe the implementation in `src/`, its supported
interfaces and its validation limits. [The vision](vision.md) separates
planned application and operating-system work from implemented features.

## Current system

OrgOS boots core 0 of a Raspberry Pi 4B into a fixed higher-half AArch64
EL1 kernel. TTBR1 supplies kernel code, data, stacks and MMIO mappings.
TTBR0 selects an empty idle root or an exact process-owned allocator root.
Development architectural diagnostics use scoped factory borrows.
Exceptions and IRQ handlers execute high; owned user faults return to a
trusted high kernel continuation.

USB/MIDI drivers and service handlers run as privileged C in a serial
foreground loop. Protected APPLICATION contexts use copied synchronous IPC
at static echo, console, time, USB, memory, system and MIDI endpoints.
Typed public clients expose observations, independent administrative
controls, instance-owned MIDI resources and SysEx. Drivers are not isolated
service processes; there is no general EL0-to-EL0 IPC or scheduler.

The independently linked console owns editing, parsing, presentation,
verification and paced generation. Default boot admits an available console
process with eight independent instance-bound grants. Fresh-instance
replacement consumes native cleanup and terminal epochs. Trusted boot,
exception and panic output remains separate. Both firmware environments
have no privileged interactive interpreter or editor.

Application capacities are 128 KiB text, 32 KiB constants, 16 KiB private
writable storage and 4 KiB stack per context. Occupied content, rounded
mappings and reserved capacity remain distinct. Dynamic loading/allocation,
resumable preemption, protected driver processes and multicore execution
remain unimplemented. Touchscreen graphics, touch input and SD
configuration loading are planned.

## Architecture and interfaces

- [Kernel loading, linking, bootstrap and normal
execution](higher-half-kernel.md)
- [Address spaces, physical memory, MMIO and DMA](address-spaces.md)
- [Protected physical image capacity](protected-image.md)
- [Exception frames, dispatch, IRQs and return](exceptions.md)
- [Serial EL0 execution and isolation diagnostic](el0-testing.md)
- [Explicit process execution and private stacks](el0-contexts.md)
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
- [Transactional process creation and destruction](application-admission.md)
- [Generalized process physical acceptance](process-creation-testing.md)
- [Normal application termination](application-termination.md)
- [Authorized subsystem policy](subsystem-policy.md)
- [USB and lower MIDI observation services](usb-midi-observations.md)
- [Application MIDI API and examples](midi-api.md)
- [USB-MIDI architecture, lifecycle and ownership](midi-architecture.md)

- [Console commands and diagnostic boundaries](console.md)
- [Trusted terminal ownership and input recovery](terminal.md)
- [Automatic console startup and recovery](console-supervisor.md)

## Build and operation

Run from the repository root:

```sh
make
```

The target build uses GNU Make and the AArch64 GNU toolchain; `CROSS`
overrides the default `aarch64-linux-gnu-` prefix. `Makefile` defines the
compilation/linkage. The image is statically linked, with no PIC/PIE or
runtime relocation. `make userspace` separately builds every selected checked
application image. The normal `CATALOG=console BOOT=console` build embeds
it and automatically admits a console process after initialization. `exit`,
Ctrl-D and `restart` lead to a fresh instance after authoritative cleanup.
`CATALOG=diagnostic BOOT=none` embeds the ordinary example without
automatic admission. Fixed development procedures retain their own
execution contracts. See
[console supervision](console-supervisor.md) and
[console operation](console.md).
On-device diagnostics exercise the current execution, IPC, memory and
lifecycle interfaces.

- [Building and running](testing.md)
- [Console diagnostics](console.md)
- [MIDI console operation](midi-testing.md)

The command guides describe implemented behaviour, ownership and side
effects. A successful build establishes compilation and linkage, not
physical device operation.

[Deferred USB hardware requests](usb-hardware-requests.md) defines the
independent `usb-hardware` grant, per-port retained request facility,
endpoint-4 wire protocol and foreground ownership/latency limits.

[Public MIDI resources](midi-resources.md) describes protected definition
provisioning, independent grants, per-instance opens, retained native
identity and application reclamation, with reusable EL0 client interfaces.

[Retained execution evidence](execution-evidence.md) defines capture,
identity, mapping proof and finalization before future space destruction.

[Allocator-backed user spaces](user-space-factory.md) defines ownership,
transactional publication, scoped borrows and safe destruction.

[Embedded image catalogue acceptance](application-catalogue-testing.md)
covers the six-build matrix, explicit mixed-image execution, footprint and
console commands for each physical Pi build.

[Configured process capacity](process-capacity-testing.md) describes full
multiprocess dispatch, high-slot ownership and physical acceptance. Process
creation and termination remain trusted kernel management operations.

[Structured process observation](process-observation.md) defines catalogue
and exact-instance IPC, ordinary console commands and the console-peer
hardware acceptance schedule.

[Dynamic user-space acceptance](dynamic-user-spaces.md) covers idle-only
boot, scoped diagnostics, allocation accounting and physical commands.
