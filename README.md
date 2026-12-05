# OrgOS

OrgOS is a small bare-metal operating system for the Raspberry Pi 4B. Its goal is
a touchscreen MIDI controller whose buttons and behaviour come from a
configuration file. The touchscreen application and configuration-file workflow
are planned; they are not implemented features.

The current implementation provides boot and FDT-based memory initialisation,
MMU/page allocation and DMA support, a UART diagnostic console, and PCIe/VL805
xHCI support for the existing internal-hub USB-MIDI path. MIDI includes USB-MIDI
packet encoding/decoding, independent receive queues and parsers per virtual
cable, nonblocking output queueing, streamed SysEx, device-generation ownership,
and logical IN/OUT ports with application capability handles.

Two static, isolated EL0 contexts share read-only code and have separate
private writable pages. They support foreground system calls and bounded
copied messages to a kernel-owned echo endpoint. Drivers and service
handlers execute at EL1; scheduling, executable loading and an EL0 console
remain unimplemented. See the [context interface](docs/el0-contexts.md).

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
- [Console commands and diagnostic boundaries](docs/console.md)
- [Build and validation](docs/testing.md)
- [Freestanding types and memory support](docs/freestanding-support.md)
- [Application-facing runtime interfaces](docs/application-runtime.md)
- [Ordinary C application startup](docs/application-startup.md)
- [Minimal runtime acceptance and evidence](docs/runtime-acceptance.md)
- [Kernel diagnostics and Pi procedure](docs/higher-half-testing.md)
- [Application MIDI API and GNU17 examples](docs/midi-api.md)
- [MIDI architecture and ownership](docs/midi-architecture.md)
- [MIDI diagnostics and physical tests](docs/midi-testing.md)

Build the Pi image with GNU Make and an AArch64 GNU toolchain:

```sh
make                       # Default acceptance image
make APP=runtime_test      # Ordinary main() startup workload
make APP=acceptance        # Restore normal firmware
```

The default toolchain prefix is `aarch64-linux-gnu-`; override `CROSS`
when needed. The build compiles `src/*.c` and `src/*.S`, links
`obj/acceptance/kernel8.elf` using `link.ld`, and produces
`obj/acceptance/kernel8.img`. It then compares and atomically publishes the
selected bytes to `kernel8.img`. `make APP=acceptance` selects the same
application explicitly; acceptance is the only permanent supported name.
Boot reporting identifies it as `Embedded application: acceptance`.
The kernel uses a static large code model, with no PIC/PIE or runtime
relocation. Compiler warnings, exception-frame layout assertions and
linker bounds remain enabled. Focused native and disposable-build fixtures
live in `tests/`; they do not establish physical behaviour. See the
[build guide](docs/testing.md).

See the [Pi validation procedure](docs/higher-half-testing.md) for
hardware checks and expected diagnostic outcomes.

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
