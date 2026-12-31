# OrgOS

OrgOS is a bare-metal Raspberry Pi 4B operating system with an independently
linked protected UART console, allocator-backed process spaces and the
supported internal-hub USB-MIDI path. Native drivers and copied IPC handlers
run at EL1 in one serial foreground loop. The process pool normally holds
four instances, selected automatically in round-robin order after explicit launch.
Ordinary EL0 computation resumes across timer quanta; the supervised console
also has a cumulative fatal budget between qualifying syscall traps.
MIDI provides logical ports, exact-instance resources,
per-cable input, queued output, streamed SysEx and console verification.

```sh
make -j4
```

The default build publishes a production console as `kernel8.img`. Use an
AArch64 GNU toolchain, default prefix `aarch64-linux-gnu-`. UART is
115200/8N1 with local echo and flow control disabled. `exit`, Ctrl-D and
`restart` complete the console and trigger fresh-instance supervision.

Use `make -j4 DIAG=staged` to build and publish one on-device diagnostic;
its catalogue and boot policy are selected automatically. For a changed
subsystem, run its focused host checks with `make test TESTS=processes`
(or memory, usb, midi, console). Host tests do not build firmware. A full
suite or a sequence of diagnostic boots is not required for every change.
`make help` lists the build and test commands.

- [Documentation](docs/README.md)
- [Build and focused tests](docs/testing.md)
- [Console commands](docs/console.md)
- [Long-term goals and roadmap](docs/vision.md)

This is an unreleased development repository. Tests cover current contracts;
documentation describes the current implementation. There is no EL1 preemption,
runtime executable loader, protected driver service,
touchscreen application or configuration-file workflow in the current code.

OrgOS is developed with the assistance of Codex. Bundled Pi firmware and
the unmodified Linux DTB in `boot/` supply its boot environment and are not
part of OrgOS.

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
