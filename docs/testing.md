# Build and tests

Use GNU Make, Python 3.9 or later and an AArch64 GNU toolchain. The default
prefix is `aarch64-linux-gnu-`; set `CROSS` to use another installation.

```sh
make -j4
```

This builds the production console, validates the application inputs,
protected images, linked kernel and raw bytes, then atomically publishes
`kernel8.img`. A successful build needs no separate checking command.
Copy that file to the Pi boot medium with the firmware/configuration in
`boot/`. UART is 115200/8N1, with local echo and flow control disabled.

## One on-device diagnostic

```sh
make -j4 DIAG=staged
```

`DIAG` selects the development build, application catalogue and console boot
policy automatically. The resulting checked image is published to the same
`kernel8.img`; copy it and reboot. Each image runs one selected procedure.
`make -j4` without `DIAG` restores the production console. See
[development procedures](development-diagnostics.md) for selectors and inputs.

`make help` lists the commands and selectors. Advanced application work can
still override `CATALOG=console|diagnostic|both` and `BOOT=console|none`.
There is no separate `FIRMWARE` setting: a selected diagnostic requires the
development build; otherwise the build is production.

## Focused host tests

Choose the group affected by the change:

```sh
make test TESTS=processes
make test TESTS="usb midi"
```

| Group | Behavior covered |
| --- | --- |
| memory | FDT parsing/relocation, MMU boot and publication guards |
| processes | Ownership, launch, scheduling, claim-free sleep/event waits, execution policies/accounting/races, grants, supervisor and reuse |
| usb | Commands, EP0, transfers, lifecycle, reset and owned requests |
| midi | Resource ownership, input readiness/loss ordering, event/SysEx I/O, verifier and generator |
| console | Console input, editor and application completion |

These compile and run only the selected host fixtures in temporary storage.
They do not build firmware, publish `kernel8.img` or run on the Pi. A native
C compiler is required (`HOST_CC` overrides it). Memory/process fixtures also
use the AArch64 toolchain for their small synthetic image inputs. Other
groups do not require that toolchain or existing target build products.

For memory-safety investigations, add a selected sanitizer run:

```sh
make test-sanitize TESTS=processes
```

`make test` without `TESTS` explicitly requests the complete host suite.
`make test-sanitize` requests the complete sanitized host suite. These are
available for broad regression work, not a routine requirement for every
work package. The runner also accepts groups directly, for example
`python3 tests/run.py console`.

## Choose verification for the change

Exercise changed behavior and the dependencies it can affect. Add a focused
case when it establishes a meaningful new contract or regression boundary.
There is no requirement to unit-test every API, rerun unchanged internal
procedures, exercise every build combination, or run both host modes for
each work package. Documentation-only edits normally need no target build.

Use hardware acceptance when the changed path needs physical evidence.
A host model or compiled image does not establish timer delivery, external
MIDI receipt or other hardware outcomes. Select relevant on-device procedures;
the selector list is a toolbox, not a mandatory boot checklist. Explain the
checks chosen and any remaining evidence needed.

## Build maintenance

- `make check` revalidates the existing selected image without rebuilding or
  repairing products. Supply `DIAG`/overrides for the selection being inspected.
- `make image DIAG=staged` builds and validates without publishing the top-level
  image. Products remain under `obj/production|development/CATALOG-BOOT/`.
- `make clean` removes generated products. It is not needed when switching
  selectors; dependencies and command/input receipts track the change.

The old `profile` and `userspace-check` targets are replaced by `image` and
`check`. Normal builds already include the necessary validation. Different
`DIAG` values share their catalogue/boot build directory; only their selection
consumer needs recompilation. Concurrent builds of one selection or the
same top-level publisher remain unsupported.
