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
| Process ownership | space-factory, processes, multiprocess, watchdog |
| Console | foreground-profile, console-peers |
| Recovery | console-fault, console-watchdog, console-completion |
| PCIe/MSI | pcie-dma, msi-software, msi-physical, noops |
| DMA | dma-owner, dma-cache, dma-edge, dma-completion |
| Control completion | ep0-match, ep0-late, ep0-recovery, out-stop |
| Release/routing | cancellation, route-fault, disable-fault |
| MIDI transport | midi-out, midi-wrap, raw-out, raw-in, midi-in-stress |
| MIDI queues | midi-backpressure |
| Exact DMA | exact-dma-in, exact-dma-out |

`DIAG=none` runs no procedure. `processes` requires diagnostic membership;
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
