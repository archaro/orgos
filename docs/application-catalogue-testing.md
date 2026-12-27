# Embedded catalogue acceptance

Use the Raspberry Pi 4B with UART 115200/8N1, no flow control and local echo
disabled. Copy the named image to the boot medium and cold boot each build.
`profile` does not publish top-level `kernel8.img`. Development procedures
for the same catalogue/boot pair share products: copy before rebuilding.
Run `userspace-check` with the same selection after every build. Host
checks establish compilation and modeled invariants; physical outcomes
below remain acceptance work on the board.

## Six-selection matrix

Build each row using `make -j4` followed by its arguments:

| Selection arguments | Image under `obj/` | Console exercise |
| --- | --- | --- |
| `CATALOG=console BOOT=console FIRMWARE=production profile` | `production/console-console/kernel8.img` | Commands A and B below |
| `CATALOG=diagnostic BOOT=none FIRMWARE=production profile` | `production/diagnostic-none/kernel8.img` | No commands; passive initialization |
| `CATALOG=both BOOT=console FIRMWARE=production profile` | `production/both-console/kernel8.img` | Commands A and B below |
| `CATALOG=console BOOT=console FIRMWARE=development DIAG=foreground-profile profile` | `development/console-console/kernel8.img` | Commands A and B during timing window |
| `CATALOG=diagnostic BOOT=none FIRMWARE=development DIAG=processes profile` | `development/diagnostic-none/kernel8.img` | No commands; automatic process procedure |
| `CATALOG=both BOOT=console FIRMWARE=development DIAG=foreground-profile profile` | `development/both-console/kernel8.img` | Commands A and B during timing window |

Require MMU initialization success and boot enumeration of exactly the
selected images. Diagnostic-only production must admit no process and
show no interactive prompt. The development process procedure must show
eight successful execution/destruction/reuse rounds and
`Generalized processes: PASS`. FINISHED alone is not PASS.

For both-image console builds, require one console process in slot 0 and
EMPTY slot 1. Adding catalogue membership must not start the diagnostic or
alter grants. Application layout/region output must identify the calling
console image, selector 1. Boot memory reporting separately lists selectors
1 and 2 and aggregate storage/padding.

Commands A, at every console boot:

```text
help
process status 0
process status 1
kmap
supervisor status
memory
page
usb devices
midi port list
irq arm
irq status
help
irq
```

Require normal input/output, exact mappings and all eight independent
console grants (mask 255). Wait for IRQ ARM to report COMPLETED. Save its
record, wait at least two seconds, then enter:

```text
restart
supervisor previous
supervisor status
process status 0
irq
page
```

Require a fresh process instance, retained previous completion and IRQ image
identity, fresh grants and stable allocation counts. Repeat with `exit`
and Ctrl-D, allowing two seconds between completions. Root PA reuse is
allowed and does not imply process identity reuse.

Commands B use the same known ACTIVE USB-MIDI device and external
sender/capture receiver in every console build. G is the numeric device
generation from `usb devices`; S is the returned SysEx session. Logical
IN 1 and OUT 2 are examples: inspect existing definitions first and use
unused IDs if needed.

```text
midi port status 1
midi port status 2
midi port bind 1 in G 0
midi port bind 2 out G 0
midi port open 1
midi port open 2
midi port resources
midi port write 2 90 3c 64
midi port write 2 80 3c 00
midi port sysex begin 2
midi port sysex write session S 01 02 03 04
midi port sysex end session S
midi port sysex status session S
midi port sysex release session S
midi port verify start 1 256 auto
midi port generate start 2 256 100
midi port verify status
midi port generate status
midi output status G
midi input status G
```

Skip BIND if matching definitions already exist. After ARMED, send the
existing 256-event `BF 66 VV` pattern, VV cycling 0..127, from a quiet
sender. Wait for input to drain and output to complete, then enter:

```text
midi port verify stop
midi port verify status
midi output losses
restart
supervisor previous
midi port resources
midi port open 1
midi port open 2
```

Require exact receive count, zero mismatches/losses, output confirmation
and matching external capture. Require original-instance resource cleanup
before fresh opens. PENDING/BLOCKED retains the old process/space. See
[MIDI testing](midi-testing.md) for full queue/session rules.

Foreground-profile builds collect for 30 seconds from first console terminal
ownership. Use the same command/traffic sequence for console-only and both.
After the window, enter `restart` to print frozen timing rows under kernel
terminal ownership. Record occupancy, protected blocks, MMU audit calls,
resume/trap, claim, root switch, reclamation and creation/destruction rows.
Rows overlap; do not add them. Compare matching board, device and workload.

## Multiprocess execution

The [multiprocess acceptance schedule](process-capacity-testing.md) covers
full configured capacity, same-image and distinct-image execution,
high-slot syscall/IPC, containment, replacement and complete accounting. It
specifies the automatic `DIAG=multiprocess` build and expected results.

## Recovery regressions

Build and boot each separately, then check its products:

```sh
make -j4 CATALOG=both BOOT=console FIRMWARE=development \
  DIAG=console-fault profile
make -j4 CATALOG=both BOOT=console FIRMWARE=development \
  DIAG=console-watchdog profile
make -j4 CATALOG=both BOOT=console FIRMWARE=development \
  DIAG=console-completion profile
```

Use `obj/development/both-console/kernel8.img`. **No console commands apply**
to any of these automatic probes. Require captured exact-instance evidence,
ordinary cleanup before fresh creation and the existing three-event fault/
timeout or immediate-completion cutoff. Neither catalogue membership nor
image identity supplies authority or a recovery bypass. Rebuild the normal
foreground-profile selection afterward for an operational console.

## Host evidence and footprint

Run the [host suites](testing.md#host-checks), including actual-path
catalogue/runtime tests and `tools/catalogue_build_test.py`. The latter
uses an isolated repository copy and checks rejection without replacing a
previous published image. `tools/image_boundary_test.py` inspects all six
linked selections and excludes privileged fixtures from production.

Footprint and occupancy-matched audit/probe costs are recorded in the
[multiprocess schedule](process-capacity-testing.md). The catalogue limit
remains two, with 256-byte entries on AArch64. Adding an unoccupied image
adds no runtime hierarchy to audits. Build-time payload hashing remains
outside routine mapping, syscall and IPC paths.
