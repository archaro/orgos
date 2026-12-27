# Process capacity and multiprocess acceptance

`src/process_limits.h` configures runtime process capacity, normally four.
Every occupied process owns an allocator-backed space. Trusted code selects
an embedded application and explicitly enters it. Process launch and
termination remain kernel-private; the console provides observations and
its own ordinary completion/restart operations.

## Fixed multiprocess procedure

```sh
make -j4 CATALOG=both BOOT=none FIRMWARE=development \
  DIAG=multiprocess profile
make CATALOG=both BOOT=none FIRMWARE=development \
  DIAG=multiprocess userspace-check
```

Cold boot `obj/development/both-none/kernel8.img` on the Raspberry Pi 4B.
Use UART 115200/8N1, no flow control or local echo. **No console commands
apply. Do not type during this automatic procedure**, even when console
text appears. Require initialization success, the full-capacity refusal
PASS row, then:

```text
Explicit multiprocess creation/dispatch/isolation/reuse/reclamation: PASS
```

FINISHED alone does not establish PASS. Save the four eight-call audit
measurements and maximum coordinator-step time. The procedure checks:

- Full configured capacity: ordinary diagnostic instances plus one console.
- Shared immutable backing for equal images, distinct backing for unequal
  images, identical VAs and independent data, stacks and all table pages.
- Correct selected entry and complete private initialization.
- Context-ID and copied echo IPC from every ordinary diagnostic, including
  high slots; independent registers, frames and lifecycle across entries.
- Creation refusal at full process/factory capacity with unchanged outputs
  and allocator accounting.
- Retained terminated occupancy, high-slot destruction, physical-page
  reuse, contained fault, watchdog timeout and fresh ordinary replacement.
- Exact-instance/image evidence, stale-reference rejection, surviving
  console execution and complete final allocator restoration.

The console receives an explicit terminal grant. Image membership and slot
number grant no authority. Each pass performs at most one application entry
and returns to the existing outer hardware/reclamation loop. Creation and
individual audit samples also progress across separate passes. This is a
finite trusted experiment, with no production runnable queue or scheduler.
Unresolved cleanup retains ownership; it never forces release to report
success.

## Console matrix and commands

Build each row separately with `make -j4`, then replace `profile` with
`userspace-check` and run that command after the build completes. Copy the
named image before another procedure rebuilds the same directory.

| Selection arguments | Image under `obj/` | Physical exercise |
| --- | --- | --- |
| `CATALOG=console BOOT=console FIRMWARE=production profile` | `production/console-console/kernel8.img` | Console commands below |
| `CATALOG=diagnostic BOOT=none FIRMWARE=production profile` | `production/diagnostic-none/kernel8.img` | No commands; passive initialization |
| `CATALOG=both BOOT=console FIRMWARE=production profile` | `production/both-console/kernel8.img` | Console commands below |
| `CATALOG=console BOOT=console FIRMWARE=development DIAG=foreground-profile profile` | `development/console-console/kernel8.img` | Console commands and matched MIDI workload |
| `CATALOG=diagnostic BOOT=none FIRMWARE=development DIAG=processes profile` | `development/diagnostic-none/kernel8.img` | No commands; automatic fixed-pair reuse procedure |
| `CATALOG=both BOOT=console FIRMWARE=development DIAG=foreground-profile profile` | `development/both-console/kernel8.img` | Console commands and matched MIDI workload |

At every console boot, enter:

```text
help
el0ctx status
el0ctx status 0
el0ctx status 2
el0ctx status 3
kmap
supervisor status
page
usb devices
midi port list
irq arm
irq status
help
irq
```

Require reported capacity four, an allocated console in slot 0, EMPTY slots
1 through 3, healthy mappings, all eight fresh grants (mask 255), normal
UART operation and completed IRQ capture. Wait at least two seconds, then:

```text
restart
supervisor previous
supervisor status
el0ctx status
irq
page
```

Require a fresh console instance, retained completion/IRQ attribution and
stable allocation counts. Repeat with `exit` and Ctrl-D, waiting two
seconds between completions. No command launches or terminates another
process. Diagnostic-only production must initialize without admission or an
interactive prompt. Both-image console firmware must start only console.

For each console selection, run the exact bidirectional short-message,
SysEx, automatic receive verification and paced output commands in
[MIDI testing](midi-testing.md). Use the same ACTIVE device/generation,
logical definitions, sender pattern and external capture. Restart while
owning resources and require original-instance cleanup before fresh opens.
The [catalogue acceptance commands](application-catalogue-testing.md)
provide the combined command sequence and generation/session placeholders.

Foreground-profile builds collect a 30-second window from first console
terminal ownership. Run the same workload as the accepted two-capacity
console image. After the window, enter `restart` so frozen timing rows
print during kernel terminal ownership. Compare resume/trap, full MMU,
stack/peer probe, claims, IPC, reclamation, USB/service gaps and external
MIDI counts. Record registered occupancy and protected-block count. Nested
rows overlap and must not be added.

## Automatic containment and diagnostic regressions

Build and cold boot each separately. **No console commands apply**:

```sh
make -j4 CATALOG=diagnostic BOOT=none FIRMWARE=development \
  DIAG=watchdog DIAG_CONTEXT=3 profile
make -j4 CATALOG=both BOOT=console FIRMWARE=development \
  DIAG=console-fault profile
make -j4 CATALOG=both BOOT=console FIRMWARE=development \
  DIAG=console-watchdog profile
make -j4 CATALOG=both BOOT=console FIRMWARE=development \
  DIAG=console-completion profile
```

The first image is `obj/development/diagnostic-none/kernel8.img`; require
contained high-slot timeout, exact process attribution and preserved slot-0
witness. The other three use `obj/development/both-console/kernel8.img`;
require retained original evidence, safe reclamation/replacement and the
existing three-event fault/timeout or immediate-completion cutoff.

Also build the following fixed procedures one at a time with
`CATALOG=diagnostic BOOT=none FIRMWARE=development DIAG=NAME profile`:
`ipc`, `syscall`, `user-copy`, `mapping`, `ipc-integration`. Boot the same
diagnostic-none path. **No console commands apply to any of them.** Require
their procedure-specific PASS outcomes. Mapping, syscall, copy and generic
IPC checks exercise configured slots; the private IPC register/continuation
integration experiment deliberately retains two participants. Rebuild the
normal foreground-profile image afterward for ordinary console operation.

## Native and linked evidence

Run the [host suites](testing.md#host-checks). The runtime suite retains
explicit capacity-two pair regressions and adds actual factory, process,
MMU, IPC, syscall, authority, terminal and reclamation paths at capacities
four and six. Only CPU transitions, physical aliases, hardware and native
MIDI completion edges are modeled. It covers high-slot allocation rollback,
full occupancy, disabled endpoint rows, exact claims, grant symmetry,
contained faults/timeouts, stale reuse, pending/blocked cleanup and console
recovery without altering an unrelated high-slot process/resource.

Production construction/selection/release is checked at all three
capacities. System/USB codecs and service observations also exercise high
selectors, exact instance matching, malformed full-width replies and
independent IRQ path bounds. MIDI global resource/session table exhaustion
uses a real third owner. A high-slot SysEx owner exercises real native
claims, unauthorized-peer rejection and original-instance death cleanup
while retaining fixed pools. Sanitizer runs use
`ASAN_OPTIONS=detect_leaks=0` with address/undefined instrumentation.

`tools/image_boundary_test.py` checks all six linked selections, production
fixture exclusion, selected payloads, static reservations and UART input
ownership. `tools/catalogue_build_test.py` checks configuration changes and
atomic publication failures in an isolated copy. Native/build checks do not
establish AArch64 execution, barrier ordering, sustained MIDI delivery or
target latency; the physical exercises above remain required.

## Memory and scaling

Current Cortex-A72/GNU kernel builds have these raw sizes and complete
physical reservation ends, including NOLOAD storage:

| Catalogue | Production bytes / end | Development bytes / end |
| --- | --- | --- |
| Console | 462,848 / `0x202000` | 606,208 / `0x299000` |
| Diagnostic | 417,792 / `0x1f7000` | 561,152 / `0x28e000` |
| Both | 544,768 / `0x216000` | 688,128 / `0x2ad000` |

Development includes capacity-sized preservation snapshots in BSS.
Production diagnostic uses one protected 2 MiB block; other matrix
selections use two, unchanged.
Every reservation remains below 16 MiB. The linked legacy data/stacks
remain 32/8 KiB; runtime process capacity does not multiply them.

A runtime space still owns ten allocator pages: 40 KiB for one console, 160
KiB at four-process occupancy. Metadata capacity grows statically; address
spaces allocate only on creation. Registry capacity is five roots in
production and seven in development; traversal uses actual occupancy.

Native occupancy checks establish one runtime hierarchy audit and eight
selected-stack AT operations for one process at capacities four and six.
Full occupancy audits four/six hierarchies and probes 20/28 stack AT
operations per entry. Retained terminated occupancy still audits all owned
hierarchies. Selected-stack validation runs once per entry; each actual
peer adds four alias translations. No payload hashing, mapping-proof cache
or reduced audit frequency is introduced.

Metadata lookup/reclamation still scans configured records. Factory ledger
exclusivity scales with actual occupied ledgers, and full audits scale with
registered hierarchies. Domain resource/session/request pools retain their
own fixed bounds. Work does not grow with historical creation count. The
procedure's step maximum measures its own work, including trusted output;
it is not a bound on EL1 USB driver execution or total service latency.
Target regressions in sustained MIDI or service gaps require investigation.

## Independent fixed limits and audit classification

| Occurrence | Contract |
| --- | --- |
| Process records, factory records, MIDI cleanup records | Migrated to configured process capacity |
| Endpoint sender masks | Removed; live claimed-process eligibility |
| Context/terminal/IRQ attribution and codecs | Migrated process selectors; exact request/instance checks |
| Console `el0ctx status` | Enumerates reported configured capacity |
| Catalogue capacity two | Independent immutable image catalogue |
| Five table pages per hierarchy | Independent address-space geometry |
| Two linked serial-test spaces/reservations | Deliberately retained legacy provisioning |
| Two IRQ samples and IRQ evidence indices | Architectural EL1/EL0 observation paths |
| Zero/one booleans and two-valued enums | Value-domain bounds, unrelated to process selectors |
| MIDI resources/sessions and USB requests | Independent domain limits; safe exhaustion retained |
| Fixed pair calculation, factory, process and private IPC experiments | Explicit two-participant test policy; full-capacity coverage is separate |
| Diagnostic witness slot zero or one | Explicit chosen witness; no binary subtraction on a high caller |
| Capacity-two native pair regressions | Deliberate test configuration, alongside four/six coverage |

All configured production slots use the same admission and ownership
contracts. Retirement of legacy static reservations, comprehensive
observation redesign and public process launch remain outside this
contract.
