# Fixed development procedures

Development firmware can select one trusted procedure at build time. These
are kernel diagnostics with fixed inputs and ownership contracts, not an
interactive privileged interpreter or an application diagnostic service.
Production excludes their executable fixtures. The ordinary diagnostic C
image is an independent catalogue member, not a privileged fixture.

```sh
make -j4 DIAG=contexts
```

This selects development mode, the diagnostic catalogue and no console boot,
validates the image and publishes `kernel8.img`. Copy that file to the Pi and
reboot. The `contexts` procedure runs automatically; no console commands apply.
All non-console selectors default to diagnostic membership and BOOT=none;
`multiprocess` defaults to both images. Console selectors default to console
membership and BOOT=console; `console-peers`, `preemption` and `timed-sleep`
default to both images.
Use the ordinary commands for `foreground-profile` and `console-peers`;
the automatic fault/watchdog/completion probes have no interactive prompt.

## Selectors

| Group | DIAG selectors |
| --- | --- |
| Allocator | page, page-run |
| Architecture | el1-svc, el0-serial, contexts, mapping |
| Isolation | context-fault, context-cross, context-alias, user-copy |
| Calls | syscall, ipc, ipc-integration |
| Process ownership | space-factory, processes, staged, multiprocess, watchdog |
| Console | foreground-profile, console-peers |
| Resumable compute | preemption |
| Timed blocking | timed-sleep |
| Recovery | console-fault, console-watchdog, console-completion |
| PCIe/MSI | pcie-dma, msi-software, msi-physical, noops |
| DMA | dma-owner, dma-cache, dma-edge, dma-completion |
| Control completion | ep0-match, ep0-late, ep0-recovery, out-stop |
| Release/routing | cancellation, route-fault, disable-fault |
| MIDI transport | midi-out, midi-wrap, raw-out, raw-in, midi-in-stress |
| MIDI queues | midi-backpressure |
| Exact DMA | exact-dma-in, exact-dma-out |

`DIAG=none` runs no procedure. `processes` and `staged` require diagnostic membership;
`multiprocess`, `console-peers`, `preemption` and `timed-sleep` require both images. Non-supervisor
fixtures select diagnostic when present, otherwise console. Architectural
serial runs use scoped factory spaces; they do not reserve permanent roots.
Fixed non-console procedures retain exclusive trusted dispatch, even after
FINISHED. They cannot run alongside the normal scheduler. Console procedures
use normal scheduling; `console-peers` observes it without dispatching privately.

For architectural context/access changes, two existing procedures suffice:

```sh
make -j4 DIAG=processes
# Copy kernel8.img and boot: thread-pointer/interleaving/reuse/exclusive
# checks and each prohibited-instruction containment line must say PASS,
# followed by Architectural process state/access policy and Generalized processes PASS.
make -j4 DIAG=watchdog
# Copy kernel8.img and boot: EL1 timer delivery, thread-pointer capture/
# kernel/peer isolation, and involuntary interruption must say PASS.
```

The process probes use normal staged APPLICATION admission, explicit launch,
syscalls, fault attribution and trusted continuations. They check FP/SIMD,
FPCR/FPSR, DAIF, counter/timer, PMU, DCC and read-only TP writes at exact fault
PCs and exception classes, with an independent yielded peer. The watchdog
remains fatal; its saved TP check adds no public evidence fields. These are
physical checks; compilation and host tests do not establish their outcomes.
Ordinary IRQ return preserves TP in the vector sidecar; no new timer policy
or synthetic interrupt model is introduced to exercise it.

Optional parameters are checked unsigned decimal values:

- `DIAG_CONTEXT`: watchdog slot, below configured process capacity.
- `DIAG_PORT`: physical MIDI/DMA downstream port 1..4.
- `DIAG_CABLE`: OUT cable for midi-out, midi-wrap and raw-out.
- `DIAG_PA`: exact-DMA page PA, 4096-byte aligned and below 3 GiB.
- `DIAG_DURATION`: milliseconds, default 30000, range 1..60000, for
  foreground-profile, raw, stress and exact-DMA procedures.

Irrelevant nonzero parameters and incompatible selections are rejected.
Physical procedures reserve their original generation/slot/connection and
refuse competing endpoint ownership. They disable automatic MIDI attachment
for that boot. Discovery/observation deadlines never authorize uncertain
DMA release. Retirement uses normal Stop/Disable, waiter and cleanup gates.

Native procedure output supplies PASS/FAIL or unavailable/inconclusive
results. FINISHED means only that execution ended. For a modified hardware
path, inspect its native result and ownership/accounting using an ordinary
capture. Do not bypass release gates to obtain a passing result.

The authoritative selector/parameter validation is
[development_config.py](../tools/development_config.py); procedure dispatch
is [procedures.c](../src/development/procedures.c).

## Staged admission acceptance

When process-admission changes need physical acceptance, build this procedure:

```sh
make -j4 DIAG=staged
```

Copy the published `kernel8.img` and boot the Pi 4B with UART
115200/8N1. `staged` requires at least two process slots. It checks the
dedicated DIAGNOSTIC READY contract and rejected application launch, then
ordinary STAGED admission, rejected entry/root selection/claim, all eight
grants, termination with a pending terminal epoch, reclamation, exact slot
reuse, fresh grant preparation and completed handover. Explicit launch must
preserve frame/data/stack and zero entries. A genuine first application
syscall claim must prevent peer launch. The finite diagnostic C application
then completes through ordinary EXIT, and factory pages must return to zero.
Expect `Staged admission/launch: PASS`; FINISHED alone is insufficient.
Blocked cleanup retains ownership and reports failure rather than forcing reuse.

For ordinary startup/recovery, boot the default production console. Inspect
`process list`, `process status SLOT` and `supervisor status`; the running
console is normally observed in SYSCALL, with nonzero resumptions. Use
`restart`, `exit` and Ctrl-D in separate runs, leaving at least two seconds
between replacements. Check fresh exact identities and initial application
state, terminal input boundaries and `supervisor previous`. Ordinary commands
remain observation-only; use the fixed staged procedure for pre-entry states.

## Event-driven console acceptance

Use the production image (`make -j4`); no new selector is required. Copy
`kernel8.img` and reboot. Leave the prompt idle, then use `context` and
`process status SLOT` for the console's slot. Retained `blocks` must be nonzero
and increase across idle input cycles. Active wait fields are normally zero
during self-observation; a running observation cannot show itself asleep.
Resume counts should cease growing continuously while idle. Check prompt wakeup,
split input/pastes, editing, ordinary commands, Ctrl-D and `restart`; output
ordering and the fresh prompt must be unchanged. There is no maximum wake-latency
guarantee across existing synchronous EL1 operations.

Using the existing [MIDI setup](midi-resources.md), bind/open IN port 1 and OUT
port 2 on the chosen device/cable. With the external sender silent, run
`midi port verify start 1 256 auto`, then send exactly 256 `BF 66 VV` messages
with VV cycling 0..127 from zero **without terminal activity**. Inspect status
afterward and stop after the sender and queues are drained: expect 256 observed,
zero mismatches and frozen PASS. Send an extra/mismatched event in a separate
run and check detection. Manual mode must still leave input untouched until
explicit `drain`.

Run `midi port generate start 2 256 100` and leave the terminal idle until
completion. Check 256 local acceptances and paced `BE 67 VV` output with external
capture. Run verification and generation together where the external routing
permits, keeping the two channel/controller patterns distinct. A full output
queue should increase backpressure with bounded future retries, preserving the
next value and never replaying an indeterminate write. Local acceptance is not
USB completion or external receipt.

Disconnect during an automatic input wait, then type a command: the console
must wake/stay usable and retain the affected activity's failure. Reconnection
must not retarget the old resource. Confirm generator failure independently if
its output device is lost. Reacquire resources explicitly after replacement.
For scheduling/recovery acceptance use the existing `DIAG=timed-sleep` build:
leave its prompt idle, exercise input/MIDI, and restart twice at least two
seconds apart. Expect `Timed sleep/context/recovery: PASS`, with the sleeper
and compute peer retaining identities and forward progress. Host predicates and
target builds do not establish UART IRQ delivery, physical context/timer behavior,
console responsiveness or external MIDI receipt.

For physical scheduler acceptance, use these three images separately:

```sh
make -j4
make -j4 DIAG=console-peers
make -j4 DIAG=console-watchdog
```

Copy `kernel8.img` and reboot after each build. In production, exercise normal
commands, MIDI operation and console restart. `console-peers` supplies both
images: two ordinary diagnostic peers in sparse slots run automatically
alongside the console. Use `process list`/`process status SLOT` to inspect their
independent identities and entries. Run `restart` twice, leaving at least two
seconds before each. Expect `Console/peer automatic interleaving: PASS` and
`Console peer recovery/isolation: PASS`; the retained peer frames, records,
data and stacks must survive both console recoveries. The diagnostic image
remains short-lived; its existing syscall boundaries supply interleaving.
`console-watchdog` must retain fatal timeouts and report
`Console recovery cutoff/evidence: PASS` after the third unexpected termination.
Compilation/host checks do not establish any of these physical outcomes.

Other selectors are available when a change affects their behavior. The
`console-fault`, `console-watchdog` and `console-completion` selectors run
automatic recovery/cutoff probes without an interactive prompt. Inspect
their native verdicts. These are optional diagnostic tools, not a required
regression sequence for each work package. Test USB/MIDI on hardware when
its changed path needs physical evidence; use external capture for delivery.

## Resumable preemption acceptance

Build, copy `kernel8.img` and reboot each selection separately:

```sh
make -j4 DIAG=preemption
make -j4 DIAG=console-watchdog
make -j4 DIAG=watchdog
```

`preemption` defaults to both catalogue images and console boot, with at least
three process slots. Expect an interactive prompt while two ORDINARY compute
instances run in slots 0 and `PROCESS_CAPACITY-1`. They issue no voluntary
syscalls during computation. Inspect `process list`, `process status SLOT`,
`irq` and `supervisor status`; exercise normal console and USB/MIDI operations.
Both compute instances must stay live with increasing preemptions and execution
ticks beyond the old 10 ms budget, zero fatal timeouts and independent identities.
The console is SUPERVISED. Note responsiveness under load, including stalls
from existing synchronous EL1 operations; there is no end-to-end latency bound.

The fixed compute payload checks a persistent start cookie, per-instance opaque
thread pointer, register patterns, NZCV, stack canaries and redundant sequence/
accumulator/memory invariants. These detect restart, skipped/repeated computation,
state corruption and peer leakage. The coordinator samples forward progress,
raw IRQ frames and exact ownership without dispatching privately. Use `restart`
twice, waiting at least two seconds before each. Expect
`Resumable compute/context/recovery: PASS` with both peer counts/ticks increasing
and their identities surviving console replacement. Output is deferred until
terminal ownership returns to the kernel; the peers continue after the verdict.

The report prints existing scheduling/MMU/root/probe timing rows and maximum
preemption stop-sample-to-continuation ticks. Scheduling duration includes the
application quantum and applicable syscall work; it is not pure switch overhead
or the execution-accounting source. Compare the probe/audit rows and partial
preemption-return measurement when assessing overhead. Report unexpectedly
large costs rather than adjusting scheduling policy from build-only evidence.

`console-watchdog` has no interactive prompt. Its nontrapping SUPERVISED fixture
must undergo multiple resumable entries before cumulative fatal exhaustion.
Expect the existing `Console recovery cutoff/evidence: PASS` after three fatal
instances, followed by degraded recovery status. The check verifies the retained
last exact instance/entry and fatal deadline across replacement. `watchdog`
retains the separate single-entry FATAL DIAGNOSTIC procedure and its complete
architectural/IRQ/ownership checks. Ordinary preemptions must not increase fatal
timeout counters. These physical results cannot be inferred from host checks.

## Timed sleep acceptance

```sh
make -j4 DIAG=timed-sleep
```

Copy `kernel8.img` to the Pi and reboot. This selects both catalogue images,
console boot and at least three process slots. Expect an interactive prompt,
a SUPERVISED periodic sleeper in slot 0 and an ORDINARY compute peer in
`PROCESS_CAPACITY-1`. The sleeper requests deadlines 200000 uptime microseconds
ahead, validates its continuation, then explicitly yields through NOP. It checks
returned uptime against each deadline without imposing a maximum wake latency.
Its stack canaries, register patterns, NZCV, thread pointer, start cookie and
redundant cycle/checksum values detect corruption or unintended restart.

Use `process list`, `process status 0`, `process status 3` (for default capacity),
`irq` and `supervisor status`, and exercise normal console/MIDI commands.
The sleeper should normally appear BLOCKED with a deadline, retain its exact
identity and have no fatal timeouts. The compute peer must continue accumulating
preemptions and execution ticks; the console must stay usable. Existing
synchronous EL1 work can still cause visible stalls and late sleep returns.

After several sleep periods, use `restart` twice, allowing at least two seconds
before each restart. At a kernel-owned terminal interval expect
`Timed sleep/context/recovery: PASS` and two retained peer identities. The slot-0
`progress` count represents completed sleeps (at least three for PASS); the
compute peer has more than ten preemptions and execution beyond the fatal-budget
duration without a fatal timeout. The coordinator waits for sufficient progress
rather than failing on a latency bound. Both peers keep running after the verdict.
The selected host `processes` group separately verifies exact no-early wake,
coincident deadlines, claim release, retained ownership/resources, frame/accounting
preservation, supervisor health and termination/reuse. Build and host results do
not establish the physical timer, context-switch or console/MIDI outcomes.
