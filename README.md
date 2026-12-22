# OrgOS

OrgOS is a small bare-metal operating system for the Raspberry Pi 4B.
The touchscreen application and configuration-file workflow are not currently
implemented features.

The current implementation provides boot and FDT-based memory initialisation,
MMU/page allocation and DMA support, a UART diagnostic console, and PCIe/VL805
xHCI support for the existing internal-hub USB-MIDI path. MIDI includes USB-MIDI
packet encoding/decoding, independent receive queues and parsers per virtual
cable, nonblocking output queueing, streamed SysEx, device-generation ownership,
and logical IN/OUT ports with application capability handles.

Two static, isolated EL0 contexts share read-only code and have separate
private writable pages. They support foreground system calls and bounded
copied messages to kernel-owned echo, raw console, time and USB endpoints.
Applications interpret commands and format structured results through public
clients. Time and USB status need no terminal or USB policy grant; USB policy
changes require explicit live instance-bound authority and persist after EXIT.
Drivers and service handlers execute at EL1. An independently linked EL0
console can be explicitly launched for bounded ASCII editing and local
`help`, `echo`, `context`, `uptime`, `usb auto [status|on|off]` and `exit`
commands.
Scheduling and dynamic executable loading remain unimplemented. See the
[context interface](docs/el0-contexts.md).

The current hardware targets the supported CME U[2|6]MIDI Pro descriptor and
endpoint format; it is not a general-purpose USB compatibility layer. Exhaustive
compatibility with multiple adapters or all physical MIDI cable combinations has
not been proven.

A largely complete MIDI API is found in `src/midi.h`. Building a MIDI application
into the EL1 kernel uses that interface and foreground integration in
`main.c`. It is not an EL0 service binding.

- [Documentation index and current implementation](docs/README.md)
- [Project vision and planned work](docs/vision.md)
- [Fixed higher-half kernel and bootstrap](docs/higher-half-kernel.md)
- [Memory, address-space and DMA contracts](docs/address-spaces.md)
- [Exception and IRQ handling](docs/exceptions.md)
- [Serial EL0 diagnostic](docs/el0-testing.md)
- [Two independent EL0 contexts](docs/el0-contexts.md)
- [Controlled user-memory access](docs/user-memory.md)
- [EL0 system-call ABI and foreground dispatch](docs/syscalls.md)
- [Copied IPC and static EL1 endpoints](docs/ipc.md)
- [EL0 IPC client integration and isolation](docs/ipc-integration.md)
- [Console commands and recovery boundaries](docs/console.md)
- [Fixed development procedures](docs/development-diagnostics.md)
- [Building and running](docs/testing.md)
- [Freestanding types and memory support](docs/freestanding-support.md)
- [Application-facing runtime interfaces](docs/application-runtime.md)
- [Ordinary C application startup](docs/application-startup.md)
- [Application MIDI API and GNU17 examples](docs/midi-api.md)
- [MIDI architecture and ownership](docs/midi-architecture.md)
- [MIDI diagnostic commands](docs/midi-testing.md)

Build the Pi image with GNU Make and an AArch64 GNU toolchain:

```sh
make                       # Build and publish the current firmware
make userspace-check       # Validate the independently linked application
```

The default toolchain prefix is `aarch64-linux-gnu-`; override `CROSS`
when needed. The build compiles `src/*.c` and `src/*.S`, links
`obj/diagnostic/kernel8.elf` using `link.ld`, and atomically publishes
`obj/diagnostic/kernel8.img` as `kernel8.img`. The embedded `diagnostic`
application is a small ordinary C example of syscall suspension, echo IPC
and normal EXIT. It does not start automatically at boot. Use
`el0ctx application start <0|1>` and explicit `el0ctx resume <0|1>` commands
to inspect it one entry at a time.
Use `make APP=console` and `make APP=console userspace-check` for the interactive
EL0 console. Launch with `terminal console [0|1] [usb-policy]`; the option
explicitly grants USB enumeration-policy control. `exit` or Ctrl-D returns
to the EL1 recovery guard. Press Enter, inspect retained evidence, then
explicitly reset before relaunch. See the
[console operation](docs/testing.md#interactive-console).
The kernel uses a static large code model, with no PIC/PIE or runtime
relocation. Compiler warnings, exception-frame layout assertions and
linker bounds remain enabled. See the [build guide](docs/testing.md).

See the [console reference](docs/console.md) for command behaviour and
resource ownership requirements.

OrgOS is developed with the assistance of Codex.

The Raspberry Pi 4B firmware and Linux DTB are included in `boot/` for
convenience. They supply the boot environment and are not part of OrgOS.

# License

Unless otherwise excepted, OrgOS source code is licensed under the MIT License.

Exceptions:

- `src/pcie.c` combines new MIT-licensed OrgOS material with ISC-licensed
adaptations from FreeBSD and OpenBSD. Original copyright and permission
notices are retained in the file.  It is therefore dual-licensed MIT/ISC.
- Firmware binaries in `boot/` are governed by the Broadcom / Raspberry Pi
firmware license.  It is available at https://github.com/raspberrypi/firmware
and is tagged `1.20260915`.
- The Linux DTB is governed by the GNU GPL version 2.0, and is used unmodified:
the sources are available at https://github.com/raspberrypi/linux.
- The full text of all licenses will be found in `LICENSES/`.
