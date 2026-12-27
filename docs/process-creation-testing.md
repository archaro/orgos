# Generalized process acceptance

Use the Raspberry Pi 4B, UART 115200/8N1, no flow control or local echo.
`profile` builds the selected image without updating top-level
`kernel8.img`. Copy each image before building another procedure for the
same selection; those procedures share an output directory. Host builds
and native fixtures do not establish physical execution or timing.

## Fixed pair, containment and reuse

```sh
make -j4 CATALOG=diagnostic BOOT=none FIRMWARE=development DIAG=processes profile
make CATALOG=diagnostic BOOT=none FIRMWARE=development DIAG=processes userspace-check
```

Boot `obj/development/diagnostic-none/kernel8.img`. **No console
commands:** the fixed procedure runs automatically. Require MMU
initialization success, eight `Process execution/destruction/reuse round N:
PASS` rows (N=0..7), `Generalized processes: PASS`, then FINISHED.

Both ordinary instances execute the selected diagnostic catalogue image via
normal creation and copied IPC, with explicit alternating entries. The
procedure checks independent frames, writable data, stacks and roots,
shared image, signed normal exit, peer preservation during an owned fault,
finalized evidence, stale-reference refusal, exact root/data/stack PA reuse
and full allocator-count restoration. A fault fixture still has APPLICATION
identity and uses the same process/factory destruction path.

Record creation/destruction totals and the 64-call full-audit totals with
zero and two processes. Development also retains the separate serial test
roots, so those audit costs include them. Report the totals and image
selection; do not equate these with production costs or add nested rows.

## Production console and resource cleanup

```sh
make -j4 CATALOG=console BOOT=console FIRMWARE=production
make CATALOG=console BOOT=console FIRMWARE=production userspace-check
```

Boot `obj/production/console-console/kernel8.img`. At the ordinary
protected prompt enter:

```text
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

Require an allocated process in slot 0, EMPTY slot 1, healthy mappings,
normal USB/MIDI observations and successful input/output. Wait for IRQ ARM
to report COMPLETED and retain the IRQ record. Wait at least two seconds
before each replacement, then enter:

```text
restart
supervisor previous
supervisor status
process status 0
irq
page
```

Require a fresh process instance and root backed by allocator pages,
retained signed restart completion, unchanged historical IRQ attribution,
all eight fresh grants and stable allocation counts after replacement.
Repeat with `exit` and Ctrl-D, waiting at least two seconds each time.
Do not confuse root PA reuse with process identity reuse.

With a known ACTIVE USB-MIDI device, run the existing matched
[MIDI acceptance commands](midi-testing.md). Open the IN/OUT resources for
its current generation, exercise bidirectional traffic and SysEx, then
restart while owning resources. Require original-instance resource cleanup
before replacement, retained definition policy and fresh opens/grants for
the new instance. A BLOCKED/PENDING cleanup must retain the old process and
space; recovery must never bypass it. Avoid changing device generation or
continuous UART input during the ordinary completion test.

## Foreground cost and fault recovery

```sh
make -j4 CATALOG=console BOOT=console FIRMWARE=development DIAG=foreground-profile profile
make CATALOG=console BOOT=console FIRMWARE=development DIAG=foreground-profile userspace-check
```

Boot `obj/development/console-console/kernel8.img`. During the 30-second
window use:

```text
help
process status 0
kmap
usb devices
midi port list
restart
supervisor previous
```

Run the same bidirectional MIDI workload as the accepted baseline. Space
reclamation and fresh creation must complete while the window is active.
Wait at least two seconds between replacements. After the window enter
`restart` to allow frozen trusted timing output under kernel terminal
ownership. Record resume/trap, dispatch, full MMU, root selection,
stack/peer probes, claim admission, reclamation and creation/destruction
rows. Compare matching board, image, USB setup and traffic; rows overlap.
Development has additional permanent diagnostic roots. Production normally
audits only the one occupied process hierarchy, whereas development also
audits those permanent roots. Native tests do not prove target latency.

Build and boot each of these separately:

```sh
make -j4 CATALOG=diagnostic BOOT=none FIRMWARE=development DIAG=watchdog \
  DIAG_CONTEXT=1 profile
make -j4 CATALOG=console BOOT=console FIRMWARE=development DIAG=console-fault profile
make -j4 CATALOG=console BOOT=console FIRMWARE=development DIAG=console-watchdog profile
make -j4 CATALOG=console BOOT=console FIRMWARE=development DIAG=console-completion profile
```

Each is automatic: **no console commands**. Require watchdog containment
and an unchanged independent peer in the first image. Console fault and
watchdog selections must retain original evidence, reclaim before fresh
creation and reach the existing three-event cutoff. Completion must reach
the immediate-completion-loop cutoff. No privileged interactive fallback
may appear.

## Passive production diagnostic and host matrix

```sh
make -j4 CATALOG=diagnostic BOOT=none FIRMWARE=production profile
make CATALOG=diagnostic BOOT=none FIRMWARE=production userspace-check
```

Boot `obj/production/diagnostic-none/kernel8.img`. Require normal
initialization with no static application root or automatic process
admission. **No console commands apply** to this passive selection.

After the six catalogue/firmware selections have been built, run `python3
tools/image_boundary_test.py`. The native application runtime suite covers
actual production/development creation and release, allocation and
attachment/admission failure injection, exact association, claims, terminal
and MIDI barriers, evidence reuse and quarantined partial-release failure.
Run affected [host checks](testing.md#host-checks), including sanitizer
variants. Physical USB delivery, barrier ordering and timing remain target
acceptance requirements.


[Full configured capacity](process-capacity-testing.md) has a separate
automatic multiprocess procedure and high-slot acceptance schedule.
