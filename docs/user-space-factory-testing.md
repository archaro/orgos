# Address-space factory acceptance

Use the Raspberry Pi 4B with UART 115200/8N1, no flow control and local echo
disabled. `profile` builds a selected image without publishing the top-level
`kernel8.img`. Copy each selected image to the boot medium before building
the next procedure: development selections share their application's
output directory. A successful host build is not hardware acceptance.

## Factory procedure

Build and boot each selection separately:

```sh
make -j4 CATALOG=diagnostic BOOT=none FIRMWARE=development DIAG=space-factory profile
make CATALOG=diagnostic BOOT=none FIRMWARE=development DIAG=space-factory userspace-check
```

Use `obj/development/diagnostic-none/kernel8.img`. There are **no console
commands**: the trusted procedure runs automatically at boot. Require:

- Two runtime spaces, identical virtual geometry and shared immutable text.
- Distinct private/table allocations and successful S1E0 read/write probes.
- Dirty reused stack/data cleared, initialized data restored, peer preserved.
- Eight `Factory selection/reuse round N: PASS` rows (N=0..7).
- `Allocator-backed space factory: PASS`, then FINISHED.
- Final allocated/free/reserved/total counts equal the original baseline,
  with the other borrowed owner unchanged throughout recycling.

PASS includes exact root/private PA reuse, stale-handle rejection and
absence of low/high backing/table aliases and guards. Neither REFUSED,
UNAVAILABLE nor FINISHED alone is PASS. The procedure never starts an
ordinary process or exposes an application-selected mapping operation.

Repeat with the real console payload:

```sh
make -j4 CATALOG=console BOOT=none FIRMWARE=development DIAG=space-factory profile
make CATALOG=console BOOT=none FIRMWARE=development DIAG=space-factory userspace-check
```

Use `obj/development/console-none/kernel8.img`. Again, **no console
commands**; the same automatic outcomes are required. This selection does
not start the interactive console. Record the `Full MMU audit, 8 calls,
empty/two runtime spaces us` pair from both boots. Divide by eight for mean
cost; repeat boots under the same USB setup to assess variation.

## Production console and recovery

```sh
make -j4 CATALOG=console BOOT=console FIRMWARE=production
make CATALOG=console BOOT=console FIRMWARE=production userspace-check
```

Boot `obj/production/console-console/kernel8.img`. Ordinary admission must
use an allocator-backed process space. At the protected console prompt
enter:

```text
process status 0
kmap
supervisor status
irq arm
irq status
help
irq
```

Require valid mappings/root restoration and normal input/output. Wait for
ARM to report COMPLETED. Save any captured IRQ record, wait at least two
seconds, then enter:

```text
restart
supervisor previous
process status 0
irq
```

Require a fresh console instance, signed previous completion, ordinary
allocator-backed operation and unchanged retained IRQ evidence. Repeat after
waiting at least two seconds using `exit` and Ctrl-D as described in
[console recovery](console-supervisor.md). Do not trigger the intentional
rapid-exit cutoff while testing ordinary replacement.

## Foreground overhead without runtime spaces

```sh
make -j4 CATALOG=console BOOT=console FIRMWARE=development DIAG=foreground-profile profile
make CATALOG=console BOOT=console FIRMWARE=development DIAG=foreground-profile userspace-check
```

Boot the development console image. Use the same console commands above;
run the matched bidirectional [MIDI workload](midi-testing.md) during the
30-second window. After the window, `restart`, `supervisor previous` and
`irq` display recovery/evidence and allow frozen timing rows to print under
kernel terminal ownership. Compare with the accepted baseline using the
same board, image selection, device and traffic. Rows overlap; do not add
them. The ordinary console owns one runtime space; development also retains the
serial diagnostic roots.

## Remaining matrix and interruption coverage

```sh
make -j4 CATALOG=diagnostic BOOT=none FIRMWARE=production profile
make CATALOG=diagnostic BOOT=none FIRMWARE=production userspace-check
```

Boot `obj/production/diagnostic-none/kernel8.img` for passive production
initialization and selection/isolation checks. It has no automatic
application admission or console interpreter, so **no console commands
apply**.

```sh
make -j4 CATALOG=diagnostic BOOT=none FIRMWARE=development DIAG=watchdog \
  DIAG_CONTEXT=1 profile
make -j4 CATALOG=console BOOT=console FIRMWARE=development DIAG=console-watchdog profile
```

Boot each separately. Both run automatically: **no console commands**.
Require the normal EL1 timer-delivery and involuntary-interruption PASS
checks in the first image; require the three-timeout supervisor cutoff and
retained exact-instance evidence in the second. Use the
[execution evidence schedule](execution-evidence-testing.md) for existing
fault, containment and supervisor-fault coverage if broad regression
acceptance is needed. Those procedures remain unchanged in purpose.

Run linked-image checks after completing the six catalogue/firmware matrix
builds:

```sh
python3 tools/image_boundary_test.py
```

Normal process ownership, explicit destruction/recreation and console
resource cleanup are covered by the [process
schedule](process-creation-testing.md).
