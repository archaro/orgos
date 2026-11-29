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

The current hardware targets the supported CME U[2|6]MIDI Pro descriptor and
endpoint format; it is not a general-purpose USB compatibility layer. Exhaustive
compatibility with multiple adapters or all physical MIDI cable combinations has
not been proven.

A largely complete MIDI API is found in `src/midi.h`. Building a MIDI application
into the kernel should just be a matter of including that file in the new
application source, and modifying `main.c` appropriately.

- [Documentation index and current implementation](docs/README.md)
- [Project vision and planned work](docs/vision.md)
- [Fixed higher-half kernel and bootstrap](docs/higher-half-kernel.md)
- [Memory, address-space and DMA contracts](docs/address-spaces.md)
- [Exception and IRQ handling](docs/exceptions.md)
- [Serial EL0 diagnostic](docs/el0-testing.md)
- [Two independent EL0 contexts](docs/el0-contexts.md)
- [Console commands and diagnostic boundaries](docs/console.md)
- [Test inventory and image-audit tools](docs/testing.md)
- [Kernel validation record and Pi procedure](docs/higher-half-testing.md)
- [Application MIDI API and GNU17 examples](docs/midi-api.md)
- [MIDI architecture and ownership](docs/midi-architecture.md)
- [MIDI regression coverage and physical tests](docs/midi-testing.md)

Build the Pi image with an AArch64 GNU toolchain and Python 3 (standard
library only); run host regressions with a native GNU17 C compiler:

```sh
make check
make
```

`make` audits the complete kernel ELF, one-way bootstrap, high VMA/LMA,
permissions, initialized pointers and raw physical image bytes before
accepting `kernel8.img`. Artifact mutation tests check rejection of broken
layouts. `make audit` repeats those checks. The kernel uses a static large
code model, with no PIC/PIE or runtime relocation. The default toolchain
prefix is `aarch64-linux-gnu-`; `CROSS`, `HOSTCC` and `HOSTCFLAGS` can be
overridden. Native high-symbol simulations require a 64-bit host compiler.

See the [validation record and Pi procedure](docs/higher-half-testing.md)
for hardware coverage, the unrecorded EL0 IRQ capture outcome and tests
not covered by that procedure.

DMA ownership/cache diagnostics and ordinary USB transfers do not establish
targeted high-address DMA integrity.

OrgOS was written with the assistance of Codex.

The Raspberry Pi 4B firmware and Linux DTB are included in `boot/` for
convenience.  They are not part of OrgOS, but have been used for testing.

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
