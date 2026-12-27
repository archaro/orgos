# OrgOS

OrgOS is a small bare-metal operating system for the Raspberry Pi 4B.
The touchscreen application and configuration-file workflow are not currently
implemented features.

The current implementation provides boot and FDT-based memory
initialisation, MMU/page allocation and DMA support, a protected UART
console, and PCIe/VL805 xHCI support for the existing internal-hub USB-MIDI
path. MIDI includes USB-MIDI packet encoding/decoding, independent receive
queues and parsers per virtual cable, nonblocking output queueing, streamed
SysEx, device-generation ownership, and logical IN/OUT ports with
application capability handles.

The configured process pool normally supports four isolated instances. Each
owns allocator-backed writable storage, stack and translation tables;
instances share immutable backing only when they select the same image.
Foreground syscalls and bounded copied IPC serve echo, raw console, time,
USB, memory, system and MIDI requests. Reusable clients provide structured
observations, independent administrative controls and instance-owned MIDI
resources/SysEx. Drivers and handlers execute at EL1; they are not isolated
service processes.

The independently linked EL0 console starts automatically with local
editing, command parsing/presentation, MIDI verification and paced output.
Eight independent administrative grants bind to each live instance.
Fresh-instance replacement consumes application-independent resource
reclamation and terminal epochs. Global subsystem policy persists across
application EXIT. Scheduling and dynamic executable loading remain
unimplemented. See the [context interface](docs/el0-contexts.md).

The current hardware targets the supported CME U[2|6]MIDI Pro descriptor and
endpoint format; it is not a general-purpose USB compatibility layer. Exhaustive
compatibility with multiple adapters or all physical MIDI cable combinations has
not been proven.

A largely complete MIDI API is found in `src/midi.h`. Building a MIDI
application into the EL1 kernel uses that native interface and foreground
integration in `main.c`. Protected EL0 applications use
`userspace/include/orgos/midi.h` and the copied service boundary.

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
- [MIDI console operation](docs/midi-testing.md)

Build the Pi image with GNU Make and an AArch64 GNU toolchain:

```sh
make                       # Build and publish the current firmware
make userspace-check       # Validate every selected independent application
```

The default toolchain prefix is `aarch64-linux-gnu-`; override `CROSS` when
needed. The build compiles `src/*.c` and `src/*.S`, links
`obj/production/console-console/kernel8.elf` using `link.ld`, and
atomically publishes `obj/production/console-console/kernel8.img` as
`kernel8.img`. The default protected console starts in context 0 with
explicit independent administrative grants and presents its command prompt
immediately. `exit`, Ctrl-D and `restart` complete the instance and trigger
bounded fresh-instance recovery. See [startup and
supervision](docs/console-supervisor.md). `CATALOG=both BOOT=console`
includes console and diagnostic images while starting only the console.
`CATALOG=diagnostic BOOT=none` selects the ordinary syscall/echo example
without automatic admission. Fixed development procedures are described in
the
[build guide](docs/testing.md). Neither firmware contains an EL1 editor or
interactive recovery interpreter. The kernel uses a static large code
model, with no PIC/PIE or runtime relocation. Compiler warnings,
exception-frame layout assertions and linker bounds remain enabled. See the
[build guide](docs/testing.md).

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
