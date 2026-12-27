# Execution evidence acceptance

Build from the repository root. UART is 115200/8N1, no flow control, local
echo disabled. Copy the selected build's `kernel8.img` to the Pi boot
medium for each row. `profile` builds without publishing the top-level
image; development selections share their application's output directory,
so copy each selected image before building the next procedure.

## Build matrix

```sh
make -j4 CATALOG=console BOOT=console FIRMWARE=production
make CATALOG=console BOOT=console FIRMWARE=production userspace-check
make -j4 CATALOG=diagnostic BOOT=none FIRMWARE=production profile
make CATALOG=diagnostic BOOT=none FIRMWARE=production userspace-check
make -j4 CATALOG=console BOOT=console FIRMWARE=development DIAG=foreground-profile profile
make CATALOG=console BOOT=console FIRMWARE=development DIAG=foreground-profile userspace-check
make -j4 CATALOG=diagnostic BOOT=none FIRMWARE=development DIAG=ipc profile
make CATALOG=diagnostic BOOT=none FIRMWARE=development DIAG=ipc userspace-check
python3 tools/image_boundary_test.py
```

Images are `obj/FIRMWARE/CATALOG-BOOT/kernel8.img`. Both console selections
below are interactive. The production diagnostic image has no automatic
admission or interpreter: observe its selected-application banner and
trusted boot; there are no console commands for that build. The development
diagnostic `ipc` image automatically runs its fixed cases: there are no
commands; require zero failures and FINISHED. Neither passive boot nor
compilation proves IRQ/fault execution.

## Interactive console checks

Use this sequence on the production console and again on development
`foreground-profile`:

```text
irq clear
irq status
irq
process status 0
supervisor status
irq arm
irq status
help
irq
```

Wait for each deferred CLEAR/ARM request to report COMPLETED. Initially
both records should be absent. After delivery, require complete/verified
records and the expected captured owner/instance/entry; an EL0 process
observation must identify the original console instance. A still-absent
path means no qualifying IRQ was delivered on that path. Use the fixed
timer test below for guaranteed EL1 and lower-EL delivery.

Once a record is present, save its output and do not arm/clear again.
Wait at least two seconds, then:

```text
restart
supervisor previous
process status 0
irq
```

Require a fresh console instance, the exact old instance and signed
completion in `supervisor previous`, and unchanged captured old identity,
PC, root, expected/inspected mapping and verdict in `irq`. Root/backing
numbers can be identical across replacement. Repeat once using `exit`,
waiting at least two seconds before exit; avoid the intentional rapid-exit
cutoff. Previous-console retention holds one outcome, not an archive.

For development `foreground-profile`, use the supported USB-MIDI peer and
run the ordinary bidirectional load during the 30-second profiling window:

```text
usb devices
midi port bind 1 in G 0
midi port bind 2 out G 0
midi port open 1
midi port open 2
midi port verify start 1 256 auto
midi port generate start 2 256 100
irq arm
irq status
irq
midi port verify status
midi port generate status
midi output status G
```

Replace G with the current ACTIVE generation. Use unused definition IDs
if 1/2 are occupied. After verifier ARMED, send BF 66 VV, VV=0..127 twice,
from the external peer; capture the generated BE 67 VV stream externally.
After queues drain, use `midi port verify stop`, then verify PASS, generator
COMPLETE and accepted/confirmed drained output with no added losses.
See [MIDI testing](midi-testing.md) for setup and interpretation. After at
least 30 seconds, run `restart`, then `supervisor previous` and `irq`.
Inspect the frozen foreground rows printed during kernel terminal
ownership. Compare against the accepted baseline under identical traffic;
rows overlap and are not additive. Reopen ports after replacement; opens
are not inherited. No target timing result is implied by host tests.

## Automatic fault, timeout and retention checks

Each command below produces a separate boot image. There are **no UART
console commands** for these fixed procedures. Observe trusted output;
REFUSED, UNAVAILABLE, FAIL or INCONCLUSIVE are not PASS.

```sh
make -j4 CATALOG=diagnostic BOOT=none FIRMWARE=development DIAG=context-fault profile
```

Require existing two-owner fault/peer checks, all eight invalid-address
cases PASS, `Invalid PC/SP containment and evidence: PASS`, and cleanup.

```sh
make -j4 CATALOG=diagnostic BOOT=none FIRMWARE=development DIAG=context-cross profile
make -j4 CATALOG=diagnostic BOOT=none FIRMWARE=development DIAG=context-alias profile
```

Boot each separately. Require both owner choices, exact FAR/site or alias
topology, independent peer completion and cleanup PASS.

```sh
make -j4 CATALOG=diagnostic BOOT=none FIRMWARE=development DIAG=watchdog \
  DIAG_CONTEXT=1 profile
```

Require EL1 timer delivery PASS, both captured IRQ paths verified, exact
slot 1 instance/entry, distinct original/trusted returned state and
`Watchdog involuntary interruption: PASS`. Peer/grant/reclamation checks
must pass and timeout timestamps must be ordered.

```sh
make -j4 CATALOG=console BOOT=console FIRMWARE=development DIAG=console-fault profile
make -j4 CATALOG=console BOOT=console FIRMWARE=development DIAG=console-watchdog profile
```

Boot each separately. Require three-failure/timeout cutoff and FINISHED.
The fault probe prints the original synchronous PC/ESR/PSTATE; the timeout
probe prints the original PC/entry/deadline/IRQ. Both print captured owner,
instance, entry and finalization. Require owner PROCESS, matching retained
instance, nonzero entry and finalized=1.

```sh
make -j4 CATALOG=diagnostic BOOT=none FIRMWARE=development DIAG=el0-serial profile
```

Require existing serial arithmetic/protection/return checks PASS, without
ordinary process admission. Native fixtures separately exercise SERIAL
IRQ attribution.

```sh
make -j4 CATALOG=diagnostic BOOT=none FIRMWARE=development DIAG=ipc-integration profile
```

Require real copied IPC clients, owned fault attribution, lifecycle and
peer checks PASS.

The watchdog procedure arms before its EL1 delivery probe and retains both
paths through lower-EL expiry. It never accepts runtime entry addresses.
Console failure probes replace the normal console workload; there is no
prompt after cutoff and no `supervisor previous` command to enter there.
Trusted output exposes the retained record instead.

Native fixtures additionally simulate root/backing reuse, poisoned source
metadata, failed inspections, spurious IRQs and stale multipart reads.
Production code does not allocate/free user spaces to perform those tests.
