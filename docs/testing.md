# Build and tests

Use GNU Make, Python 3.9 or later and an AArch64 GNU toolchain. The default
prefix is `aarch64-linux-gnu-`; set `CROSS` to use another installation.

```sh
make -j4
make userspace-check
```

The default selection is `CATALOG=console BOOT=console
FIRMWARE=production`. A normal build atomically publishes its checked image
as `kernel8.img`. `profile` builds without publishing. Selected products
are under `obj/FIRMWARE/CATALOG-BOOT/`; run `userspace-check` with the same
selection after the build has finished. Checks inspect existing products
without repairing them. See [image selection](userspace-images.md).

Copy `kernel8.img` to the configured Pi boot medium with the firmware and
configuration in `boot/`. UART is 115200/8N1 with local echo and flow control
disabled. Normal console startup needs no initial Enter.

## Focused automated suite

```sh
make test
make test-sanitize
```

The suite builds and validates a production both-image console and a
development diagnostic image, then runs native checks in temporary storage.
It does not publish an image or keep test-result datasets. A native C
compiler is required; `HOST_CC` selects it. Sanitizer mode enables ASan and
UBSan for the host fixtures, with non-PIE binaries and frame pointers.

Run one or more groups directly when changing a subsystem:

```sh
python3 tests/run.py memory processes
python3 tests/run.py usb --sanitize
python3 tests/run.py midi console
```

| Group | Current functionality |
| --- | --- |
| memory | FDT relocation/parsing, MMU boot and publication guards |
| processes | Private mappings/copies, staged launch, grants/handover, supervisor, exact reuse and accounting |
| usb | Commands, EP0, transfers, lifecycle, reset and owned requests |
| midi | Resource authority, event/SysEx I/O, verifier and generator |
| console | Actual console input, editor and completion behaviour |

Fixtures call production mechanisms with modeled CPU, timer, UART, MMIO or
USB boundaries. Hardware-specific changes should also use the relevant
[development procedure](development-diagnostics.md) or ordinary console
operation. A compiled image or host model does not itself execute hardware.

Keep tests under `tests/` focused on current contracts. Add a case for a
meaningful behaviour or boundary, sharing the existing models where useful.
Do not restore sprint schedules, historical datasets, performance comparison
archives or exhaustive configuration sweeps. `make clean` removes generated
build products; it does not remove source tests.
