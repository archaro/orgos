# H2.11.7 catalogue acceptance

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
el0ctx status 0
el0ctx status 1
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
el0ctx status 0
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

## Mixed-image execution

```sh
make -j4 CATALOG=both BOOT=none FIRMWARE=development \
  DIAG=mixed-images profile
make CATALOG=both BOOT=none FIRMWARE=development \
  DIAG=mixed-images userspace-check
```

Boot `obj/development/both-none/kernel8.img`. **No console commands apply.**
Do not type during the automatic procedure, even if console text appears.
Require both ordinary images admitted simultaneously at identical VAs,
then `Mixed-image explicit execution/isolation/survival/reclamation: PASS`
and FINISHED. The diagnostic executes normal NOP/context-ID/echo IPC and
exits with status zero. The console receives an explicit terminal grant,
continues after diagnostic destruction, then terminates and is destroyed.
PASS checks distinct text/constants/private/stack/table backing, correct
selected entry/template, peer preservation and complete allocator recovery.
At most one explicit application entry occurs per foreground pass; normal
hardware service and reclamation run between entries. No scheduler is used.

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

Current Cortex-A72 GNU/O2 kernel builds use the following raw image sizes
and complete physical reservation ends (including NOLOAD):

| Catalogue | Production bytes / end | Development bytes / end |
| --- | --- | --- |
| Console | 462,848 / `0x201000` | 602,112 / `0x27a000` |
| Diagnostic | 417,792 / `0x1f6000` | 557,056 / `0x26f000` |
| Both | 544,768 / `0x215000` | 684,032 / `0x28e000` |

All reservations remain
below 16 MiB. Production diagnostic uses one protected 2 MiB block; other
rows use two. Both-image production adds 81,920 payload bytes to console
and stays within two blocks. Boot reports actual inter-image padding;
current ordinary payload sizes are page multiples, so it is zero.
Catalogue entries occupy 256 bytes each on AArch64. Capacity remains two
processes, each with ten allocator pages and five table pages. Adding an
unoccupied catalogue entry adds no user hierarchy to routine audits.
Compiler reports give 464 bytes for the production creation helper and
576 bytes for the mixed procedure, excluding callees. Its 20 KiB peer
snapshots reside in development BSS. Catalogue validation uses 64/80-byte
frames for singleton/both builds.
Canonical membership adds constant-time pointer/range checks; there is no
runtime payload hashing. Exact MMU audits and root/resource barriers retain
their frequency and scope. Target timings and USB/MIDI results must be
recorded on hardware; compiler frame sizes are not measured stack peaks.
