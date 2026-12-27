# Fixed development procedures

Production excludes privileged procedure dispatch and fixtures. Ordinary
image membership uses `CATALOG=console|diagnostic|both`;
`BOOT=console|none` independently controls automatic console startup. The
default is a production console. The ordinary diagnostic C application is
distinct from privileged diagnostic execution fixtures.

The generated fixed-test policy selects the ordinary diagnostic image when
included, otherwise the console image, for non-supervisor procedures and
scoped serial-test spaces. Each creation call passes that canonical
selection explicitly. Supervisor probes select console; `multiprocess`
selects each image by name. Privileged DIAGNOSTIC entries remain separate
linked executable fixtures with their existing zero-data initialization.

## Selection and invocation

Compatible procedures share one `FIRMWARE=development` configuration. Select
one fixed procedure through trusted build configuration, then cold boot its
image. There is no UART diagnostic command interpreter, boot command
language, function-address parameter or diagnostic IPC service. Development
firmware with `DIAG=none` runs no procedure. Merely linking its implementation
does not execute a test.

```sh
make CATALOG=console BOOT=console FIRMWARE=production
make CATALOG=diagnostic BOOT=none FIRMWARE=development DIAG=ipc
make CATALOG=console BOOT=none FIRMWARE=development DIAG=raw-in DIAG_PORT=3
```

Each invocation publishes its selected bytes to `kernel8.img`. Products
live under `obj/FIRMWARE/CATALOG-BOOT/`. `profile` builds without
publishing. Command stamps and generated selection dependencies prevent
stale configuration reuse. Console procedures require `BOOT=console`; other
nonempty fixed procedures require `BOOT=none`. Concurrent publishers or
concurrent builds of the same configuration remain unsupported. Select one
procedure per boot, retaining UART output before rebooting for another. No
runtime command starts another procedure.

Configuration is a closed set: unknown selections, invalid bounds and
incompatible application environments fail the build. Optional parameters
are unsigned decimal integers, including physical addresses. No environment
or application data is interpreted as diagnostic arguments on target.

- **`DIAG`**: Exactly one fixed procedure name; default `none`

- **`DIAG_CONTEXT`**: Watchdog process slot within configured capacity;
  default 0; nonzero rejected elsewhere

- **`DIAG_PORT`**: Required internal-hub downstream port 1..4 for physical
  procedures; zero elsewhere

- **`DIAG_CABLE`**: OUT cable 0..15 for `midi-out`, `midi-wrap`, `raw-out`;
  default 0; nonzero rejected elsewhere

- **`DIAG_PA`**: Required exact DMA page PA, decimal, aligned 4096 and
  below 3 GiB; zero elsewhere; allocator still validates actual RAM,
  reservation and ownership

- **`DIAG_DURATION`**: Observation window in ms, 1..60000, default 30000;
  configurable only for raw IN/OUT, stress, exact DMA and foreground
  profiling


Physical discovery waits at most 30 seconds for exactly one ACTIVE,
completely enumerated target on the selected port. Its generation, slot and
physical connection are then pinned; a replacement is never rediscovered.
Trusted preparation disables automatic MIDI attachment before downstream
enumeration, reserving endpoints from their first incarnation. It does not
stop or seize existing production services. Existing production receiver,
output or raw transfer ownership refuses admission. Other device ownership
checks remain in the native mechanisms.

## Procedure catalogue

All entries require development firmware. Both application selections are
compatible unless stated. Fixed procedures run after normal boot; no
application console launch is needed. `foreground-profile` automatically
starts and measures the normal console; fixed supervisor probes start their
declared EL0 workload instead. No test executes inside an application IPC
claim.

`Idle` below means no active transition or service claim and the established
idle kernel root. `EMPTY` means both static contexts, unless a narrower
contract is stated. Hardware procedures retain their own driver admission
checks; an unavailable device, interrupt route or allocator is not PASS.

- **`none`**: No selected diagnostic; No diagnostic effects

- **`page`**: Allocate 32 pages; allocator available with sufficient free
  pages; Patterns, rejection and exact allocator-accounting restoration

- **`page-run`**: Contiguous four-page run aligned to 16 pages; Alignment,
  patterns, rejection and accounting restoration

- **`el1-svc`**: EL1 context and high-vector/handler test; Idle;
  Register/stack integrity and translation evidence

- **`el0-serial`**: Serial fixed EL0 arithmetic, SVC and expected
  protection faults; idle foreground and room for two scoped factory
  borrows; exact fault sites, canaries, RX/RW-XN boundaries, return
  integrity and allocator-baseline restoration. No process slot is used.

- **`contexts`**: Two cooperative contexts, Idle and EMPTY; Interleaved
  slices, 42 result, peer frame/data/stack preservation, deterministic
  reset

- **`context-fault`**: Contained forbidden kernel-PA read and fixed
  unmapped/misaligned/non-executable PC and invalid SP evidence cases on
  both slots, Idle and EMPTY;
  Both fault-owner choices, independent peer completion, fault evidence
  before reset

- **`context-cross`**: Forbidden peer backing read, Idle and EMPTY; Both
  owner choices, exact FAR/site, peer preservation and cleanup

- **`context-alias`**: Forbidden own physical backing alias, Idle and
  EMPTY; Both owner choices, exact fault and peer preservation, reset

- **`mapping`**: High kernel execution, RAM boundary translations and
  application mappings; Subtests retain distinct contracts; application
  test requires EMPTY and Idle; mapping/backing/guards/padding/admission
  evidence and cleanup

- **`user-copy`**: Idle and EMPTY; Cross-page copies, bounds, padding, peer
  denial, state matrix and deterministic scrubbing; reset owned slots

- **`syscall`**: Idle and EMPTY; Independent/interleaved ABI, lifecycle,
  contained faults, retained exit state and cleanup

- **`ipc`**: Idle and EMPTY; USB policy observation available; Transport,
  authority, confidential copies, service cases; restore enabled policy,
  release claims/reset contexts; does not restore old deadlines

- **`ipc-integration`**: Idle and EMPTY; Real assembly clients and copied
  transport, peer faults, mapping integrity; reset owned contexts

- **`space-factory`**: Idle, EMPTY ordinary contexts, KERNEL terminal;
  construct/select/probe two allocator-backed spaces, eight repeated
  destruction/reconstruction rounds with root/private PA reuse, immutable
  sharing, peer preservation and allocator-baseline restoration. No
  ordinary process admission; print zero/two-runtime full-audit costs.

- **`multiprocess`**: Requires `CATALOG=both BOOT=none`. Fill configured
  capacity with ordinary diagnostic instances and one console instance.
  Verify shared/distinct immutable backing, independent private ownership,
  full-capacity refusal and successful high-slot context-ID/echo dispatch.
  Retain terminated processes for audit measurements, recycle the highest
  slot through contained fault, watchdog timeout and ordinary replacement,
  check stale references and surviving peers, then restore allocator counts.
  Each foreground pass performs at most one application entry. Require
  `Explicit multiprocess creation/dispatch/isolation/reuse/reclamation: PASS`
  and FINISHED. No console commands apply; do not type during the test.
  See [multiprocess acceptance](process-capacity-testing.md).

- **`console-peers`**: Requires `CATALOG=both BOOT=console`. Admit ordinary
  diagnostic peers in slot zero and the highest slot, then let supervision
  select another slot. Execute peers with at most one total application
  entry per outer pass, retain their completed instances and compare their
  frames, records, data and stacks across two console completions. Use
  ordinary `application`/`process` observations and spaced `restart`
  commands. Require `Console peer recovery/isolation: PASS (completions 2)`.
  Peers remain retained until reboot; production has no launch controls.
  See [the physical commands](process-observation.md).

- **`processes`**: CATALOG=diagnostic BOOT=none, Idle, EMPTY, KERNEL terminal; create two
  ordinary allocator-backed APPLICATION instances, alternate copied IPC,
  verify independent backing/frames, contain an owned fault, destroy and
  repeat eight rounds with exact physical-page reuse and accounting
  restoration. Reports creation/destruction and zero/two-process audit
  timings. Automatic procedure; no console commands. See
  [physical process acceptance](process-creation-testing.md).

- **`watchdog`**: Idle, EMPTY, KERNEL terminal, timer and IRQ delivery
  ready; Real EL1 timer delivery, nontrapping EL0 interruption,
  lifetime/authority/reuse gates, peer integrity; timeout evidence retained
  until its fixed procedure performs cleanup/reset

- **`pcie-dma`**: Translation mechanism available; no DMA performed; 3 GiB
  ceiling, overflow, zero length and NULL rejection

- **`msi-software`**: PCIe/DMA and safe disabled endpoint interrupt state;
  Software-pended GIC IRQ 180; verifies disabled/cleared route on
  completion

- **`msi-physical`**: Same controller admission; no competing command; Two
  real VL805 No Ops with delivery/rearm and disarming verification

- **`dma-owner`**: Available allocator/cache/DMA geometry; CPU/device owner
  transitions, directions, accounting restoration

- **`dma-cache`**: Available allocator/cache/DMA geometry; Directional
  visibility patterns and exact cleanup

- **`dma-edge`**: Available allocator/cache/DMA geometry; Alignment, extent
  and rejection boundaries, restoration

- **`dma-completion`**: Synthetic private events; Full-width TD,
  code/residual/length and sentinel classification; no physical transfer
  claim

- **`ep0-match`**: Synthetic private TDs/waiters; Matching and
  controller-ring boundaries; no hardware mutation

- **`ep0-late`**: Synthetic private owner/waiter; Late success/error
  ownership reconciliation

- **`ep0-recovery`**: Synthetic private device; Recovery classification
  preserving ownership uncertainty

- **`out-stop`**: Synthetic private device/completion; Complementary OUT
  completion classification and stop reconciliation

- **`cancellation`**: Synthetic private fixtures; Both xHCI
  cancellation/stop verification and USB lifecycle fault paths

- **`route-fault`**: Synthetic private dispatcher/waiters; Completion
  routing and mismatch isolation

- **`disable-fault`**: Synthetic private device/lifecycle fixtures; Both
  Disable Slot release gates and lifecycle failure isolation

- **`noops`**: Running healthy controller/command ring; 600 sequential
  commands, one per foreground pass; normal USB service between commands

- **`midi-out`**: Physical port and supported OUT cable, exclusive
  endpoint; Direct Note On/Off with 250 ms foreground-serviced interval and
  identity recheck; inspect external receiver; retire

- **`midi-wrap`**: Physical port and supported OUT cable, exclusive
  endpoint; 520 direct transfers, at least two wraps, exact TRB sequence;
  bounded serviced waits; external receiver required; retire

- **`raw-out`**: Physical port, supported OUT cable, exclusive endpoint;
  Submit fixed BF 66 20 once, foreground progress, retained state/result,
  reap only as permitted, retire even on uncertainty

- **`raw-in`**: Physical port, exclusive IN receiver; Arm, await one
  transfer, print bounded snapshot and identity/completion evidence; retire

- **`midi-in-stress`**: Physical port, exclusive IN receiver, independent
  sender; 600 BF 66 VV packets, native TRB progression and at least 520
  separate transfers; PASS/FAIL/INCONCLUSIVE retained; retire before
  bookkeeping reset

- **`midi-backpressure`**: Synthetic private MIDI input record; Per-cable
  saturation, loss and independent cable progress; no production queue
  consumption

- **`exact-dma-in`**: Physical port, exact free PA, exclusive endpoint;
  Four-byte DMA IN using exactly requested page, retained full-width
  bus/TRB/CPU ownership and sentinel checks; retire

- **`exact-dma-out`**: Same exact-address contract; Four-byte 0B BF 66 20
  transfer, retained programmed-bus/completion evidence; retire

- **`foreground-profile`**: `CATALOG=console BOOT=console`; automatically start console; Start
  on first APPLICATION terminal ownership, freeze after configured window,
  print during safe KERNEL ownership on exit/restart; nested rows overlap

- **`console-fault`**: `CATALOG=console BOOT=console`; normal supervisor with fixed EL0 BRK;
  retain original fault and stop at the third unexpected termination

- **`console-watchdog`**: `CATALOG=console BOOT=console`; normal supervisor with fixed
  nontrapping spin; retain watchdog evidence and stop at the third timeout

- **`console-completion`**: `CATALOG=console BOOT=console`; normal supervisor with fixed
  EXIT-zero; stop the third short run without counting unexpected failure

All three probes use normal instance lifetime, grants and terminal epochs.
They have no additional parameters and enable no recovery editor. See
[supervision](console-supervisor.md) for build and acceptance contracts.


MSI procedures deliberately boot with continuous MSI disabled; other
procedures preserve the normal MSI boot policy. The existing physical tests
verify route disarming rather than claiming restoration of all prior
controller configuration. Physical test firmware leaves MIDI automatic
attachment disabled for that boot. No new application administrative grant
is implied by procedure selection.

## Ownership, phases and evidence

There is no privileged recovery input consumer. The coordinator preserves
normal USB/MIDI and lifetime servicing on each outer pass. Existing
synchronous driver operations retain their bounded native
waits. `midi-out` and `midi-wrap` also service the foreground in their fixed
waits. This is a finite set of specific procedures, not a general job system.

Raw/exact/stress procedures have discovery, admission, progress, inspection
and retirement phases. At an observation deadline, report INCONCLUSIVE;
never infer quiescence from timeout, cancellation or disconnect. Teardown
arms the original generation's normal lifecycle and progresses it in the
foreground. Stop/Disable, reconciliation, waiter release, DMA cleanup and
record recycling remain native ownership decisions. Failed admission does
not release unrelated allocations. Failed or blocked retirement retains
resources/evidence; it does not force reuse. A retirement inspection window
of 30 seconds bounds coordinator waiting, not hardware ownership.

Procedure-specific native outcomes and UART evidence remain authoritative.
The coordinator's FINISHED message means execution ended, not aggregate
PASS. Copy and retain the UART log before reboot. Context fault details are
printed before owned test slots are reset; the watchdog retains its timeout
record until explicit reset. Exact-DMA status is printed before and after
retirement, and its native record remains retained. Stress status is printed
before retirement/reset. Raw OUT is inspected before reaping. A pending
lifecycle may continue after the coordinator reports blocked retirement.

## Production boundaries

Production MSI configuration/disarming uses `gic_pcie_msi_test_finish` and
`xhci_msi_test_set_enabled`; those helpers are production mechanisms.
Synchronous Bulk OUT also serves USB-MIDI quirk initialization. The fixed
diagnostic page has reserved backing but no executable EL0 leaf or accepted
diagnostic entry in production. Application occupied text/constants,
guards, table capacity and exact audit boundaries remain authoritative.
The shared EL0 return-integrity assembly serves ordinary contexts.

## Verification

Run `python3 tools/development_test.py` for selection validation and modeled
coordinator refusal/progress/retirement. After building both applications
in both firmware environments, run
`python3 tools/image_boundary_test.py` for actual image, source
selection, diagnostic exclusion, UART ownership and static bounds.

On target, inspect the selected procedure's native outcome and cleanup;
FINISHED alone is not PASS. Physical procedures pin the selected original
generation and do not seize existing endpoint owners. Start external OUT
capture before boot; send IN data only after ARMED. Stress expects 600
BF 66 VV packets with cyclic 0..127 values and at least 520 separate
transfers. Too few transfers is INCONCLUSIVE. Exact IN expects one
four-byte packet and reports sentinel mismatches. Exact-address refusal
is not successful DMA; timeout is not permission to recycle a buffer.

Use [MIDI operation](midi-testing.md) for application verifier/generator
commands and foreground profiling. Host models do not establish physical
interrupt delivery, cache/DMA ordering or external MIDI receipt.
