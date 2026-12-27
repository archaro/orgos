# Application and process observation

The ordinary console consumes read-only operations on system endpoint 6.
An immutable catalogue entry describes an available executable; boot policy
selects automatic console startup; a process is one admitted instance of
an image. Several processes can share one image. Process-owned address
spaces, the single execution context per process, domain grants and console
supervision remain distinct authoritative mechanisms.

## Discovery and exact inspection

All operations require a live APPLICATION caller with its exact foreground
syscall claim. Catalogue metadata and process summaries require no domain
grant. Physical mappings, compact exception records, diagnostic verdicts
and paged raw evidence require the existing memory-observation grant.
Membership, slot number and terminal ownership grant no authority.

Wire integers are little endian. Replies begin with a u32 observation
result and reserved zero u32. AVAILABLE is 0, UNAVAILABLE 1, END 2, STALE 3
and ABSENT 4. Nonavailable results have an entirely zero payload. Requests
with an index use u32 at offset zero and reserved zero u32 at offset four.
Exact requests add a nonzero u64 instance at offset eight. Unknown
operations return ENOSYS; malformed lengths/reserved fields/selectors
return EINVAL; insufficient reply capacity returns ENOBUFS. Authorization
precedes operation-specific shape checks. Errors publish no reply bytes.

| Operation | Request | Reply bytes | Results |
| --- | --- | --- | --- |
| PROCESS_TABLE (44) | Empty | 32 | AVAILABLE, UNAVAILABLE |
| PROCESS_SLOT (45) | Slot, 8 bytes | 48 | AVAILABLE, UNAVAILABLE, ABSENT, END |
| PROCESS (11) | Exact reference, 16 bytes | 192 | AVAILABLE, UNAVAILABLE, STALE |
| PROCESS_MAPPING (12) | Exact reference | 168 | AVAILABLE, UNAVAILABLE, STALE |
| PROCESS_FAULT (13) | Exact reference | 88 | AVAILABLE, UNAVAILABLE, STALE, ABSENT |
| PROCESS_TIMEOUT (14) | Exact reference | 88 | AVAILABLE, UNAVAILABLE, STALE, ABSENT |
| PROCESS_DIAGNOSTIC (15) | Exact reference | 88 | AVAILABLE, UNAVAILABLE, STALE |
| CATALOGUE (46) | Empty | 32 | AVAILABLE, UNAVAILABLE |
| APPLICATION (47) | Catalogue index, 8 bytes | 240 | AVAILABLE, UNAVAILABLE, END |

PROCESS_TABLE contains u64 capacity, occupied and available counts.
Occupied includes every nonempty retained or quarantined record; available
counts only eligible EMPTY records. Their sum equals configured capacity.
PROCESS_SLOT enumerates each slot independently. Index equal to capacity
returns END; greater indices reject. EMPTY returns ABSENT. An available
record contains u64 slot, instance, execution state, allocated and corrupt.
An unpublished quarantined candidate has instance zero, state QUARANTINED
and allocated/corrupt set. It has no admitted process reference and cannot
be inspected through exact process operations. It still consumes capacity.

For a nonzero discovery result, retain `(slot, instance)` for every detail
call. An absent or replaced association returns STALE, including a process
destroyed since discovery. Never retry inspection with instance zero or
silently recapture a new reference. System-wide atomicity is not promised;
each record is copied coherently within serialized foreground IPC.

PROCESS exposes the exact reference, execution/workload/lifetime states,
reclamation, termination/completion and signed application-exit status,
resumptions/yields, live-application status, canonical application selector
and 32-byte image identity, allocation/corruption/association flags and
execution result/failure counters. Its ordered fields are specified in
[system information](system-information.md#process-11). A failed ownership
association leaves application selector/digest zero and marks association
unavailable. It does not dereference retained invalid backing. Mapping
inspection returns UNAVAILABLE for that association; independently captured
exception evidence can remain available.

Fault/timeout absence differs from unavailable evidence. Historic records
are copied from capture, with their original process, image and entry;
current mappings or recycled physical addresses never reinterpret them.
Paged evidence binds every subsequent page to the discovered exact
instance, entry and IRQ sequence where applicable. Strong entry audits can
prevent further EL0 execution after ownership corruption. Observation does
not bypass those audits to keep a damaged console running.

CATALOGUE contains u64 count, capacity and boot selector (zero for none).
APPLICATION indices cover the immutable catalogue count; count returns END
and greater indices reject. After the header its u64 fields are index,
selector and boot-selected, followed by a 16-byte NUL-terminated zero-padded
name and 32 raw identity bytes. Sixteen further u64 fields are entry,
payload bytes, text start/occupied/mapped bytes, constants
start/occupied/mapped bytes, initialized-data start/bytes, BSS start/bytes,
writable start/bytes and stack start/bytes. Four reserved u64 words are
zero. These are logical addresses and sizes, never physical backing or
privileged aliases. Clients validate lengths, enum/boolean ranges,
selectors, echoed associations, name/padding, reserved words and extents.
Calling-process layout/region observations retain their separate meaning.

## Console commands

- `application list` enumerates embedded images and configured boot selection.
- `application status console` or `application status diagnostic` displays
  canonical identity, section sizes, entry and virtual layout. A missing
  image is reported as not embedded.
- `process list` displays capacity/occupancy and one concise row per occupied
  slot: instance, application, execution, lifetime and reclamation. An
  unpublished quarantined record is labeled without inventing an identity.
- `process status SLOT` discovers once, retains the exact reference, then
  inspects lifetime, allocation, permitted mappings and exception evidence.
  Disappearance or replacement stops the inspection with an explicit
  instance-changed message. Proven missing exception records do not suppress
  independently available watchdog observations.

Catalogue and process inspection use the `application` and `process`
command families.
`supervisor status`, `supervisor previous`, `terminal`, `kmap`, `page` and
IRQ observations retain their useful policy, historical and memory views.
No command creates, terminates, grants authority or schedules a process.

## Memory and foreground cost

Current Cortex-A72/GNU builds have these raw image sizes and complete
physical reservation ends, including NOLOAD storage:

| Catalogue | Production bytes / end | Development bytes / end |
| --- | --- | --- |
| Console | 471,040 / `0x1f7000` | 618,496 / `0x283000` |
| Diagnostic | 421,888 / `0x1eb000` | 565,248 / `0x276000` |
| Both | 557,056 / `0x20c000` | 708,608 / `0x299000` |

All reservations remain below 16 MiB. Production console and diagnostic use
one protected 2 MiB block; other matrix selections use two. Runtime backing
remains ten allocator pages (40 KiB) per admitted process, including
retained terminated instances. The peer procedure therefore retains 120 KiB
for its two diagnostic instances and console. Its preservation snapshots
use bounded development BSS, independently of the process pool.

Catalogue queries inspect one canonical entry. Occupancy scans configured
process records once; slot and exact-instance queries inspect only the
requested association. They do not hash payloads, add historical scans or
change unrelated syscall paths. Full mapping audits and actual-peer stack
probes retain their existing frequency and validation. Target service gaps
and sustained MIDI delivery still require the physical comparison below.

## Physical Pi acceptance

Use a Raspberry Pi 4B and UART 115200/8N1 without flow control/local echo.
Build and cold boot every selection below. Run `userspace-check` with the
same selection arguments after each build; copy its named image before a
subsequent build changes that directory.

| Build after `make -j4` | Image under `obj/` | Physical exercise |
| --- | --- | --- |
| `CATALOG=console BOOT=console FIRMWARE=production profile` | `production/console-console/kernel8.img` | Console sequence below; one embedded image |
| `CATALOG=both BOOT=console FIRMWARE=production profile` | `production/both-console/kernel8.img` | Console sequence; two embedded images, one process |
| `CATALOG=diagnostic BOOT=none FIRMWARE=production profile` | `production/diagnostic-none/kernel8.img` | No commands; passive initialization, no admission/prompt |
| `CATALOG=console BOOT=console FIRMWARE=development DIAG=foreground-profile profile` | `development/console-console/kernel8.img` | Console/MIDI sequence and timing |
| `CATALOG=both BOOT=console FIRMWARE=development DIAG=foreground-profile profile` | `development/both-console/kernel8.img` | Console/MIDI sequence and timing |
| `CATALOG=diagnostic BOOT=none FIRMWARE=development DIAG=processes profile` | `development/diagnostic-none/kernel8.img` | No commands; automatic process reuse PASS |

For every console selection, enter:

```text
help
application list
application status console
application status diagnostic
process list
process status 0
process status 3
supervisor status
supervisor previous
terminal status
kmap
page
usb devices
midi port list
irq arm
irq status
help
irq
```

Require configured capacity four, one occupied process and three available
slots, the console's exact instance/application, and an explicit EMPTY
report for slot 3. With an empty boot table the first eligible slot is zero;
that is allocation order, not authority. A console-only catalogue reports
that diagnostic is not embedded. Both-image firmware lists diagnostic even
without a diagnostic process. Require healthy mappings, grants 255/255 and
attributable IRQ evidence. Wait at least two seconds, then enter:

```text
restart
process list
supervisor status
supervisor previous
page
```

Require a new exact instance, preserved previous completion attribution,
fresh grants and stable allocator counts. Repeat with `exit` and Ctrl-D,
spacing completions by two seconds. Run the exact bidirectional short MIDI,
SysEx, verification and paced output commands in
[MIDI testing](midi-testing.md) with unchanged external device/capture.
Restart while resources are owned and verify original-instance cleanup.
The [combined command sequence](application-catalogue-testing.md) includes
all device-generation/session placeholders. For foreground profiling, use
the same traffic as the accepted console build, wait for the 30-second
window, then `restart` to print frozen timing during kernel terminal
ownership. Compare USB/service gaps and external MIDI counts; overlapping
profiling rows must not be added.

For occupied-slot supervision, build:

```sh
make -j4 CATALOG=both BOOT=console FIRMWARE=development \
  DIAG=console-peers profile
make CATALOG=both BOOT=console FIRMWARE=development \
  DIAG=console-peers userspace-check
```

Boot `obj/development/both-console/kernel8.img`. Wait for the prompt, then:

```text
application list
process list
process status 0
process status 1
process status 3
supervisor status
page
```

Require ordinary diagnostic instances retained TERMINATED/COMPLETE in
slots 0 and 3, a live console in slot 1, and slot 2 available. Slots 0 and 3
share an image identity; console has another identity. Retained instances
retain their allocation and are not available for admission. Wait two
seconds and enter `restart`; inspect the same commands plus
`supervisor previous`. Wait another two seconds and `restart` again.
Require a fresh console instance on each admission, grants 255/255 and:

```text
Console peer recovery/isolation: PASS (completions 2)
```

The trusted procedure compares both peers' saved frames, process records,
data and stacks across recovery. It arbitrates peer/console entries so
there is at most one total entry per outer iteration, preserving USB/MIDI
service opportunities. Peers remain retained until reboot. Continue normal
USB/MIDI commands and verify console recovery leaves physical operation
intact. The prompt does not expose process-management controls.

Also build `CATALOG=both BOOT=none FIRMWARE=development DIAG=multiprocess`
with `profile` and `userspace-check`. Boot
`obj/development/both-none/kernel8.img`: **no commands apply; do not type**.
Require the full-capacity refusal and explicit multiprocess
creation/dispatch/isolation/reuse/reclamation PASS rows. Build
`CATALOG=both BOOT=console FIRMWARE=development` separately with
`DIAG=console-fault`, `console-watchdog` and `console-completion`. Boot each
`both-console` image with **no commands** and require the documented
three-event cutoff with retained original evidence. These builds test
containment/recovery without adding production controls.

Native tests cover actual copied IPC and lifetime/factory paths at
capacities four and six, singleton/multiple catalogue codecs, malformed
requests/replies, stale reuse, pending/blocked cleanup, unpublished and
retained quarantine, restricted observations and console-peer recovery.
Quarantine snapshots are tested at the production read-only snapshot
boundary where entry audits intentionally prohibit a new application
claim. Native models do not establish AArch64 execution, barrier behavior,
USB/MIDI delivery or target latency; physical acceptance remains required.
