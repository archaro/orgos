# Fixed development procedures

Production firmware excludes development procedure dispatch, fixtures and
native diagnostic frontends. `APP=console` and `APP=diagnostic` select the
embedded ordinary C application independently of the firmware environment.
The default firmware environment is `FIRMWARE=production`; the default
application is `APP=console`. The example application is not a
privileged diagnostic execution facility.

## Selection and invocation

Compatible procedures share one `FIRMWARE=development` configuration. Select
one fixed procedure through trusted build configuration, then cold boot its
image. There is no UART diagnostic command interpreter, boot command
language, function-address parameter or diagnostic IPC service. Development
firmware with `DIAG=none` runs no procedure. Merely linking its implementation
does not execute a test.

```sh
make APP=console FIRMWARE=production
make APP=diagnostic FIRMWARE=development DIAG=ipc
make APP=console FIRMWARE=development DIAG=raw-in DIAG_PORT=3
```

Each invocation publishes its selected bytes to `kernel8.img`. Production
products remain under `obj/APP/`; development products use
`obj/development/APP/`. `profile` builds without publishing. Command stamps
and generated selection dependencies prevent stale configuration reuse.
Concurrent publishers or concurrent builds of the same configuration remain
unsupported. Select one procedure per boot, retaining UART output before
rebooting for another. No runtime command starts another procedure.

Configuration is a closed set: unknown selections, invalid bounds and
incompatible application environments fail the build. Optional parameters
are unsigned decimal integers, including physical addresses. No environment
or application data is interpreted as diagnostic arguments on target.

- **`DIAG`**: Exactly one catalogue name; default `none`

- **`DIAG_CONTEXT`**: Watchdog slot 0 or 1; default 0; nonzero rejected
  elsewhere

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
  protection faults; Idle, context 0 stack unowned; Exact fault sites,
  canaries, RX/RW-XN boundaries and return integrity; context 1 need not be
  EMPTY

- **`contexts`**: Two cooperative contexts, Idle and EMPTY; Interleaved
  slices, 42 result, peer frame/data/stack preservation, deterministic
  reset

- **`context-fault`**: Contained forbidden kernel-PA read, Idle and EMPTY;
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

- **`foreground-profile`**: `APP=console`; automatically start console; Start
  on first APPLICATION terminal ownership, freeze after configured window,
  print during safe KERNEL ownership on exit/restart; nested rows overlap

- **`console-fault`**: `APP=console`; normal supervisor with fixed EL0 BRK;
  retain original fault and stop at the third unexpected termination

- **`console-watchdog`**: `APP=console`; normal supervisor with fixed
  nontrapping spin; retain watchdog evidence and stop at the third timeout

- **`console-completion`**: `APP=console`; normal supervisor with fixed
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

## Reconciled frontend disposition

- **Boot/FDT/MMU/allocator, IRQ/exception/watchdog, copies, syscall/IPC,
  instance lifetime and authority**: Authoritative production mechanisms;
  no generic test execution interface

- **USB/xHCI discovery, DMA/cache ownership, lifecycle/recovery, MIDI
  parser/queues/output/resources/SysEx**: Authoritative production
  mechanisms and structured public services; ordinary servicing preserved

- **Memory/FDT/page/cache/IRQ/context/kmap/PCIe observations and narrow
  controls**: EL0 clients of existing endpoints 5/6; retained privileged
  data providers are production mechanisms

- **USB observations, enumeration/recovery/live hub/lifecycle requests and
  MIDI policy/provisioning/I/O**: EL0 clients of endpoints 4/7 and existing
  grants; duplicate native operational frontends removed

- **`page test`, `page runtest`, `svc`, `el0`, `el0ctx start ...`, `kmap
  test`, `usermem test`, `syscall test`, `ipc test`, `ipc integration`,
  `watchdog test`**: Retained fixed procedures listed above; UART
  invocation removed

- **`pci dma test`, `pci msi test`, `pci msi repeat-test`**: Retained
  `pcie-dma`, `msi-software`, `msi-physical`; native MSI mode frontend
  removed

- **`dma owner/cache/edge`, `dma usb test/in/out/status/retire`**: Retained
  synthetic and phased exact-DMA procedures; no application-selected PA

- **`usb test
  ep0match/ep0late/ep0recovery/stopout/faultpaths/routefault/disablefault/
  noops`**:
  Retained named procedures; complementary subtests remain together

- **`usb test midiout/midiwrap/midiasync/midiin stream/read/stress`**:
  Retained fixed physical procedures and automatic bounded phase
  transitions; no command parser

- **Native `midi input selftest`**: Retained `midi-backpressure`

- **Native port open/close/read/write/SysEx arrays and formatting,
  automatic-MIDI and USB controls**: Obsolete frontends; production
  services and EL0 clients replace them; no remaining diagnostic caller
  needs native console setup

- **Native verifier/generator**: Already retired; EL0 policy remains the
  sole operational implementation

- **Native `midi cleanup`**: Redundant observer; EL0 exact context/instance
  aggregate observation remains

- **`terminal timing start/status/stop`**: Fixed trusted
  `foreground-profile`; no runtime diagnostic command

- **Former EL1 `help`, `uptime`, manual console launch, context stepping
  and recovery editor**: Removed. EL0 supplies help/uptime and read-only
  context/terminal observations. Automatic supervision supplies admission,
  execution and replacement; fixed context/IPC procedures cover native
  lifecycle diagnostics. No recovery build selection or shell remains.


`gic_pcie_msi_test_finish` and `xhci_msi_test_set_enabled` retain historical
names but are also used by production MSI disarming/configuration. They are
production mechanisms, not removed test-only consumers. Synchronous Bulk
OUT also remains necessary for production USB-MIDI quirk initialization.
The reserved diagnostic page retains its physical layout reservation but
has no executable EL0 leaf or accepted diagnostic entry in production.
Application occupied text/constants, guards, table capacity and exact
audit boundaries remain intact. Production application context diagnostic
observation reports not applicable without linking a diagnostic oracle.
The full EL0 return-integrity assembly is a production mechanism shared by
ordinary contexts; it is not discarded with the serial EL0 fixture.

## Verification and target acceptance

Run `python3 tools/development_test.py` for strict configuration and modeled
coordinator refusal/progress/uncertainty tests. Existing native image,
capacity/lifetime/watchdog, RAM, public service and MIDI fixtures remain
host procedures. Run `python3 tools/development_isolation_test.py` after
building both firmware/application combinations for final ELF, source and
static-limit checks. These checks do not execute AArch64 hardware paths.

On the Pi, boot each selected procedure and retain all outcome lines, not
just FINISHED. Require the catalogue's expected outcomes and cleanup. Test
`DIAG=none`: boot should show no selected procedure or diagnostic effects;
no editor or command registration symbols may survive in privileged code.
For architecture
coverage, select each relevant named architecture procedure in separate
boots. For physical coverage, connect the supported adapter to the selected
port, start external OUT capture before boot, and send IN data only after
ARMED. Exact PA admission may legitimately refuse a reserved/unavailable
page; never substitute an address or infer a physical PASS from refusal.

For stress, send BF 66 VV cyclic values 0..127 slowly enough to produce at
least 520 separate transfers across 600 packets. Too few transfers is
INCONCLUSIVE, not PASS. Exact IN expects one four-byte USB-MIDI packet and
reports any sentinel mismatch. Retain teardown/ownership evidence for every
physical run. Safe host fault fixtures do not establish a physical failure
was induced or recovered on the Pi.

Finally boot production `APP=console`. It automatically admits context 0
with independent administrative grants; run sustained receive, paced
output and concurrent procedures in [MIDI testing](midi-testing.md).
Compare measured rates/gaps with the accepted application implementation,
recording local acceptance separately from USB completion and external
capture. No MIDI pacing, FIFO capacity, work limit or permission policy is
changed by development isolation. Physical regression acceptance remains
necessary; compilation or host modeling cannot establish its result.
