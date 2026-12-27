# Dynamic user address spaces and acceptance

Every user root, stack and writable-data extent comes from the existing
page allocator through one authoritative factory ledger. No process slot
has permanent physical backing. Empty ordinary boot has an empty factory,
zero allocated user pages and only the permanent idle TTBR0 registration.
Embedded immutable images remain linked and shared by matching instances.

Permanent infrastructure comprises bootstrap tables, final upper-table
capacity, the idle root, kernel stack, vectors, immutable payloads and
bounded process/factory metadata. These remain kernel reservations. A
factory space instead owns ten allocator pages: four contiguous writable
pages, one stack page and five independently acquired table pages. Common
user VAs, guards, permissions and capacities are unchanged.

## Ownership, selection and diagnostic scope

`user_space_factory.c` pins the permanent kernel layout; every user
ownership check uses its ledger. Validation retains RAM and allocation membership,
complete aligned extents, exact direct-map aliases, kernel exclusion,
mutual non-overlap, canonical image association and every expected mapping
word, including absent entries and guards. Table PAs never serve as owner
identities or execution credentials.

The dense registry has one idle entry plus occupied factory entries. Each
user entry has a nonzero factory generation. Trusted process selection
requires the exact attached `(slot, instance)`; diagnostic selection
requires a current scoped owner/generation/token/description borrow.
`mmu_restore_kernel_space()` selects idle explicitly. No raw-pointer user
selector or generation-zero user registration exists. Borrow return and
space destruction require inactive idle execution, and cannot expire a
lease while its root remains selected. Registry withdrawal and the existing
DSB/TTBR/TLBI/DSB/ISB sequence precede release. Full audits retain their
established frequency.

The fixed serial architectural procedure uses two unadmitted DIAGNOSTIC
factory spaces. Its selected borrow supplies the stack and private data;
the other is a mapping/isolation witness. Dedicated shared diagnostic code
retains its exact-site SVC and expected-fault whitelist, register checks,
trusted EL1 continuation and IRQ evidence. It returns both borrows and
destroys both spaces after recoverable outcomes, comparing complete page
statistics with its baseline. Uncertain ownership or hardware state never
authorizes forced release. Process-execution and lifetime diagnostics use
ordinary process creation instead of this architectural scope.

The space-factory procedure preserves the other borrowed owner's data,
stack, description, table references and table contents while recycling one
owner. It no longer relies on an independently provisioned static witness.
Historical records retain copied addresses and descriptors; they neither
pin allocations nor reinterpret replacement backing.

## Reservation and allocation observations

The linked reservation ends exactly at the exclusive kernel-stack end.
Linker assertions and native linked-image checks compare that end with the
actual load-segment extents and reproduce code/data accounting from section
content. Shared payloads are counted once. Bootstrap clearing still covers
kernel BSS; private user data and stacks are initialized only by creation.
Only the complete linked kernel extent is excluded from page allocation,
independently of rounded protected-map coverage.

Boot diagnostics report permanent table capacity, actual upper-table use,
registered TTBR0 count, shared image storage and fixed process/factory
metadata. Metadata and embedded storage are permanent subsets; neither is
added again to total allocation. Runtime pages are added once to the kernel
reservation for total allocated storage.

`memory` and `page` expose a 208-byte public SUMMARY with permanent bytes,
shared storage, metadata and authoritative user-page totals. User categories
are disjoint: live process, retained terminated process, quarantined and
unadmitted diagnostic pages. Their sum equals user pages, which are a
subset of all allocated pages. USB and other allocator users retain their
own accounting. Partial release counts only still-owned ledger entries.
Malformed or unavailable accounting has an explicit validity flag. See
[the memory wire contract](memory-information.md).

Current matrix image reservations are listed in
[process observation](process-observation.md#memory-and-foreground-cost).
Production console and diagnostic each use one protected 2 MiB block;
production both-image and development selections use two. Raw files omit
NOLOAD storage and therefore cannot establish reservation size alone.

## Physical Pi checks

Use Raspberry Pi 4B UART 115200/8N1, without local echo or flow control.
Build from the repository root. After every build run the same selection
with `userspace-check` replacing `profile`. Copy the named image before a
later build overwrites its directory. A passing build does not establish
physical execution, cache/TLB ordering, DMA delivery or service latency.

| Build after `make -j4` | Image under `obj/` | Console input and expected result |
| --- | --- | --- |
| `CATALOG=console BOOT=console FIRMWARE=production profile` | `production/console-console/kernel8.img` | Ordinary console sequence below |
| `CATALOG=diagnostic BOOT=none FIRMWARE=production profile` | `production/diagnostic-none/kernel8.img` | No commands; initialize without a process or prompt |
| `CATALOG=both BOOT=console FIRMWARE=production profile` | `production/both-console/kernel8.img` | Ordinary console sequence; two catalogue entries |
| `CATALOG=both BOOT=none FIRMWARE=production profile` | `production/both-none/kernel8.img` | No commands; both images present, no admission/prompt |
| `CATALOG=console BOOT=console FIRMWARE=development DIAG=foreground-profile profile` | `development/console-console/kernel8.img` | Ordinary sequence and matched MIDI/timing workload |
| `CATALOG=diagnostic BOOT=none FIRMWARE=development DIAG=el0-serial profile` | `development/diagnostic-none/kernel8.img` | No commands; serial architectural PASS |
| `CATALOG=both BOOT=console FIRMWARE=development DIAG=console-peers profile` | `development/both-console/kernel8.img` | Peer sequence below |

Require initialization success. Ordinary boot and automatic serial/factory
procedures report one registered TTBR0 root and zero user allocation pages
before their first admission or borrow. The console-peer procedure explicitly
admits two peers during setup, so its boot report instead shows three roots
and twenty live user pages before console admission.
Permanent table capacity is 72 pages in both firmware selections; actual
upper-table use also includes partial RAM-bank boundary tables. Save raw
image size, complete reservation end and protected-block count from
`profile`. Do not interpret protected coverage as reserved allocator pages.
There are no linked private-data or user-stack categories.

For ordinary console images, enter:

```text
help
application list
process list
process status 0
process status 3
memory
page
kmap
supervisor status
usb devices
midi port list
irq arm
irq status
help
irq
```

With an otherwise empty table, require one console instance, three
available slots and ten live user pages. Slot 3 reports EMPTY. User total
is an allocated-page subset; shared storage and metadata are permanent
subsets. Require healthy mappings and grants 255/255. A diagnostic image
listed by `application list` need not have a process. Wait at least two
seconds, then:

```text
restart
process list
page
supervisor status
supervisor previous
```

Require a new exact console instance, restored user-page totals after old
instance destruction, fresh grants and attributable prior evidence. Repeat
with `exit` and Ctrl-D, spacing completions by two seconds. Allocator totals
may also reflect independent USB activity; compare user categories and
stable device conditions.

For automatic serial validation use the matrix selection above. **Type no
commands.** Require `EL0 execution test: PASS`, calculation 42, SVC round
trip, expected privileged-register fault, verified kernel-read/code-write/
stack-execute faults, intact code/data canaries and zero user/kernel
register mismatches. PASS also requires complete allocator restoration.
The register/cache behavior must be established on the Pi; native models
exercise only the production C coordination and validation paths.

Also cold boot these fixed development selections one at a time. Build
with `CATALOG=diagnostic BOOT=none FIRMWARE=development DIAG=NAME profile`:

| NAME | Image | Input and expected result |
| --- | --- | --- |
| `space-factory` | `obj/development/diagnostic-none/kernel8.img` | No commands; eight selection/reuse PASS rows, factory PASS and baseline restoration |
| `contexts` | Same path | No commands; independent register/stack progress and cleanup PASS |
| `context-fault` | Same path | No commands; both fault owners, peer survival and evidence PASS |
| `context-cross` | Same path | No commands; peer-backing denial and cleanup PASS |
| `context-alias` | Same path | No commands; own physical-alias denial and cleanup PASS |
| `mapping` | Same path | No commands; configured process mappings, permissions and guard PASS |
| `user-copy` | Same path | No commands; controlled-copy boundaries and isolation PASS |
| `syscall` | Same path | No commands; syscall claims, completion and retained state PASS |
| `ipc` | Same path | No commands; copied transport, service authorization and validation PASS |
| `ipc-integration` | Same path | No commands; two private participants, continuation/register isolation PASS |
| `processes` | Same path | No commands; eight process destruction/reuse rounds and baseline PASS |
| `watchdog DIAG_CONTEXT=3` | Same path | No commands; contained high-slot timeout, exact evidence and surviving witness PASS |

Repeat the `space-factory` and `el0-serial` selections with
`CATALOG=console BOOT=none`. Boot `obj/development/console-none/kernel8.img`
with **no commands**; require the same automatic outcomes with the other
canonical image. No ordinary console is admitted by this boot policy.

For multi-image full-capacity execution:

```sh
make -j4 CATALOG=both BOOT=none FIRMWARE=development \
  DIAG=multiprocess profile
make CATALOG=both BOOT=none FIRMWARE=development \
  DIAG=multiprocess userspace-check
```

Boot `obj/development/both-none/kernel8.img`. **No commands apply.** Require
full-capacity creation refusal, high-slot fault/watchdog/reuse isolation,
allocator restoration and the explicit multiprocess PASS row.

For console-peer operation, use the matrix build and wait for its prompt:

```text
application list
process list
process status 0
process status 1
process status 3
page
supervisor status
```

Require diagnostic instances in slots 0 and 3 retained TERMINATED/COMPLETE,
a live console in slot 1, and slot 2 available. User pages total 30: ten
live and twenty retained. Retained completed allocations are occupied and
unavailable for reuse. Enter `restart` twice, waiting for each prompt and
at least two seconds between completions. Inspect `page`, `process list`
and `supervisor previous` after each. Require fresh console grants, stable
user categories, unchanged peer identities and:

```text
Console peer recovery/isolation: PASS (completions 2)
```

The peers remain retained until reboot. Trusted foreground dispatch still
performs at most one total application entry per outer pass.

For every ordinary/peer console build, run the exact short-message,
SysEx, verifier and paced-output commands in [MIDI testing](midi-testing.md)
under the supported device/generation and external capture. The
[combined catalogue sequence](application-catalogue-testing.md) supplies
all resource/session placeholders. Restart while owning resources and
require cleanup by the original instance before fresh opens. Compare
matched USB/MIDI traffic and foreground service gaps. For profile builds,
wait for the 30-second window and `restart` to print frozen timing rows.
Record protected blocks as well as actual factory occupancy: removing
linked backing can reduce protected coverage independently of occupancy.
Do not add overlapping timing rows.

## Native evidence and fixed bounds

The application/runtime, MMU boot and RAM suites use the production
allocator, factory, mapping builder, independent validators and process
owner. Boot cases cover production/development, capacities two/four/six
and one/two protected blocks, with no user preallocation. Negative cases
reject malformed bootstrap/idle/registry state before upper publication.
Mapping witnesses are dynamically acquired scoped borrows, not another
provisioner. Serial cases exercise actual coordinator cleanup, whitelist,
IRQ capture, active-resource rejection, reuse and fourteen allocation-fail
boundaries across two spaces. Native corruption snapshots do not bypass
entry audits to manufacture a claim after an ownership failure.

Legitimate independent limits remain: one idle lower root; permanent upper
and bootstrap capacities; two architectural IRQ paths; a two-entry image
catalogue; five table pages per user hierarchy; and explicitly paired
calculation, alias and private IPC experiments. Native service fixtures
may model CPU aliases with fixed host arrays; these are test hardware
models, never firmware roots or an alternate allocation/ownership path.
Domain resource pools retain their existing limits and safe exhaustion.
Process capacity remains four normally, with two/four/six regression
configurations. No slot grants authority, and general process creation
accepts a canonical application argument rather than a compile-time image.

No scheduling, public process controls, runtime loading or extra contexts
within a process are introduced. Physical evidence remains required for
AArch64 transitions, ordering, peripheral support and sustained traffic.
