# Fixed development procedures

Development firmware can select one trusted procedure at build time. These
are kernel diagnostics with fixed inputs and ownership contracts, not an
interactive privileged interpreter or an application diagnostic service.
Production excludes their executable fixtures. The ordinary diagnostic C
image is an independent catalogue member, not a privileged fixture.

```sh
make -j4 CATALOG=diagnostic BOOT=none FIRMWARE=development \
  DIAG=contexts profile
make CATALOG=diagnostic BOOT=none FIRMWARE=development \
  DIAG=contexts userspace-check
```

Boot the selected `obj/development/diagnostic-none/kernel8.img`. The
`contexts` procedure runs automatically; no console commands apply.
Non-console procedures generally require BOOT=none and empty process slots,
idle root and no service claim. Console procedures require BOOT=console.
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
| Recovery | console-fault, console-watchdog, console-completion |
| PCIe/MSI | pcie-dma, msi-software, msi-physical, noops |
| DMA | dma-owner, dma-cache, dma-edge, dma-completion |
| Control completion | ep0-match, ep0-late, ep0-recovery, out-stop |
| Release/routing | cancellation, route-fault, disable-fault |
| MIDI transport | midi-out, midi-wrap, raw-out, raw-in, midi-in-stress |
| MIDI queues | midi-backpressure |
| Exact DMA | exact-dma-in, exact-dma-out |

`DIAG=none` runs no procedure. `processes` and `staged` require diagnostic membership;
`multiprocess` and `console-peers` require both images. Non-supervisor
fixtures select diagnostic when present, otherwise console. Architectural
serial runs use scoped factory spaces; they do not reserve permanent roots.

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

Build and check the fixed procedure sequentially, then boot its selected image:

```sh
make -j4 CATALOG=diagnostic BOOT=none FIRMWARE=development DIAG=staged profile
make CATALOG=diagnostic BOOT=none FIRMWARE=development DIAG=staged userspace-check
```

Boot `obj/development/diagnostic-none/kernel8.img` on the Pi 4B with UART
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

Build/check and boot the relevant regression selectors separately:
`processes`, `user-copy`, `mapping`, `ipc`, `ipc-integration`, `watchdog`,
`multiprocess` and `console-peers`. The latter two require both catalogue
images; console-peers requires BOOT=console. Also exercise `console-fault`,
`console-watchdog` and `console-completion` with console boot and inspect
their native recovery cutoff/evidence verdicts. Continue ordinary USB/MIDI
input and externally captured output during console use. A target build or
host-model PASS does not establish any of these physical outcomes.
