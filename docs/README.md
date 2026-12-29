# OrgOS documentation

OrgOS boots a Raspberry Pi 4B into a higher-half EL1 kernel with isolated
EL0 application instances, a UART console and the supported internal-hub
USB-MIDI path. The current system uses one serial foreground loop.

## Build and use

- [Build, run and test](testing.md)
- [Console commands](console.md)
- [Fixed development procedures](development-diagnostics.md)

## Kernel and application interfaces

- [Bootstrap and foreground execution](higher-half-kernel.md)
- [Memory, address spaces and DMA](address-spaces.md)
- [Embedded images and build selections](userspace-images.md)
- [Process ownership and execution](el0-contexts.md)
- [Termination and reclamation](instance-lifetime.md)
- [Console supervision](console-supervisor.md)
- [Execution watchdog and retained evidence](execution-watchdog.md)
- [System calls and copied IPC](ipc.md)
- [Application C runtime](application-runtime.md)

## USB and MIDI

- [USB hardware ownership and requests](usb-hardware-requests.md)
- [Native MIDI API](midi-api.md)
- [Application MIDI resources](midi-resources.md)
- [MIDI events, output and SysEx](midi-io.md)
- [Console verifier and generator](midi-work.md)

[Project vision](vision.md) contains long-term goals and the roadmap.
The other guides describe current behaviour. Headers and implementations
linked from those guides define exact types, selectors and wire layouts.
