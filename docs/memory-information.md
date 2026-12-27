# Memory information service

Endpoint 5 supplies binary observations to ordinary APPLICATION instances
under the existing synchronous IPC claim and controlled-copy transport.
`orgos/memory.h` is the reusable client; the EL0 console supplies parsing
and presentation. The service has no console, mailbox-refresh, allocation
or memory-access operation. Endpoints 1 through 4 are unchanged.

## Sources and validity

`main.c` records the results of its existing UART-clock, board-revision and
ARM-memory startup mailbox transactions. No additional mailbox transaction
is needed for caching. `startup_observations.c` records once, normalizes
failed observations to invalid/zero and supplies only a const trusted view.
Mailbox timeout, ownership, cache and poisoned-buffer behavior is unchanged.

Board revision is a raw observation. Installed RAM is separately tagged as
an estimate from the existing modern-revision decoder; an old or unknown
encoding can have a valid revision but no RAM estimate. The firmware ARM
allocation is a distinct base/size observation, not total installed RAM,
mapped RAM or allocator-free memory. Startup ARM-query failure remains
boot-fatal under the existing MMU initialization contract; its invalid
protocol representation is verified with a development fixture.

The raw firmware UART rate remains unavailable when its query fails. The
configured UART divisor clock input separately records the value actually
passed to `uart_init()`: either that successful firmware rate or the existing
48 MHz fallback assumption. This is configuration provenance, not a measured
physical clock. The console labels cached startup observations explicitly.
There is no public refresh operation.

`memory_information_init()` caches one validated FDT memory report during
boot, after physical-memory/MMU/page initialization. No FDT parsing runs
inside IPC. It preserves the firmware bank and header/node reservation
records, including overlapping or out-of-RAM reservations. The processed
inventory comes directly from `physmem_get_map()`, with its separate kernel,
original-FDT and low-page reservations. Both inventories remain immutable
after boot. No generation, cursor or cross-call snapshot protocol is needed.

Mapped bytes come from `mmu_ram_mapped_bytes()`. Live allocator counts come
from `page_get_stats()`, not reservation-size summation. Allocator reservation
accounting clips to RAM and counts each intersected page once. Inventory
records deliberately preserve overlaps and reservations outside RAM; their
sizes are not allocator accounting. Page statistics are one foreground
observation per SUMMARY, not a snapshot spanning multiple calls.

## Disclosure and authority

SUMMARY is public to eligible APPLICATION callers. It contains sizes,
counts, geometry, revision/clock metadata and validity, without physical
base/end addresses or individual inventory records. All other operations
require a separate memory-observation grant. Entire address-bearing replies
are restricted, including END and UNAVAILABLE record observations; the
service never sends addresses for the client to hide.

`memory_observation_authority` owns one domain-specific trusted association
using the shared instance helper. Grant admission requires a healthy,
quiescent READY/YIELDED APPLICATION. Each restricted call independently checks
the trusted sender, current live instance and owned syscall claim. Neither
terminal ownership, image identity nor a USB grant supplies this authority.
Termination, reset and successful replacement revoke the matching grant.
Stale revocation cannot revoke a replacement or peer. This read-only grant
has no asynchronous resources and does not alter memory or USB policy.

Trusted automatic boot policy independently grants low-level observation
to each fresh console instance before terminal entry. Ordinary admission
confers no such authority. No application grant or privileged launch
command exists; see [supervision](console-supervisor.md).

Address observation confers no permission to access it. Existing user-only
mapping, physical-alias denial, controlled-copy and lifetime barriers remain
unchanged. Grant denial returns EACCES and zero reply length, without
partially populated replies or address-bearing failure details.

## Wire protocol

`memory_abi.h` is the only staged kernel constants header for this service.
Selectors remain full-width uint64 registers. Every multibyte payload field
is explicitly little-endian. Booleans are exactly 0/1. Reserved bytes are
zero. Native C structures, enum representations and pointers are never
serialized. All replies fit the existing 256-byte transport bound.

| Operation | Number | Exact request | Exact successful reply | Authority |
| --- | --- | --- | --- | --- |
| SUMMARY | 0 | Empty | 208 bytes | Public APPLICATION |
| STARTUP_ADDRESS | 1 | Empty | 16 bytes | Memory observation |
| FDT_BANK | 2 | 8-byte index | 32 bytes | Memory observation |
| FDT_RESERVATION | 3 | 8-byte index | 32 bytes | Memory observation |
| PHYSICAL_BANK | 4 | 8-byte index | 32 bytes | Memory observation |
| PHYSICAL_RESERVATION | 5 | 8-byte index | 32 bytes | Memory observation |

SUMMARY fields:

| Offset | Encoding | Meaning |
| --- | --- | --- |
| 0..6 | Seven bool bytes | Validity flags, ordered as below |
| 7 | Zero byte | Reserved |
| 8 | u32 | Startup board revision |
| 12 | u32 | Startup firmware UART Hz |
| 16 | u32 | Configured UART divisor clock input Hz |
| 20 | u32 | UART source: 0 unavailable, 1 firmware, 2 fallback assumption |
| 24 | u64 | Estimated installed bytes |
| 32 | u64 | Firmware ARM allocation size, widened from u32 |
| 40 | u64 | MMU mapped RAM bytes |
| 48 | u64 | Page size, always 4096 bytes |
| 56/64/72/80 | Four u64 | Total/reserved/allocated/free page counts |
| 88/89 | Two bool bytes | FDT/processed physical inventory validity |
| 90..95 | Six zero bytes | Reserved |
| 96/100 | Two u32 | FDT bank/reservation counts |
| 104/108 | Two u32 | FDT root address/size cells |
| 112/116 | Two u32 | Processed bank/reservation counts |
| 120/128 | Two u64 | Processed/FDT described RAM bytes |
| 136 | Bool byte | User allocation accounting validity |
| 137..143 | Seven zero bytes | Reserved |
| 144 | u64 | Complete permanent kernel reservation bytes |
| 152 | u64 | Shared image storage bytes, a permanent subset |
| 160 | u64 | Fixed process/factory metadata bytes, a permanent subset |
| 168 | u64 | Total allocator-owned user pages |
| 176/184 | Two u64 | Live/retained process pages |
| 192/200 | Two u64 | Quarantined/unadmitted user pages |

The first seven flags are board revision, installed estimate, ARM allocation,
firmware UART rate, UART configuration, mapped RAM and page statistics.
Fields associated with invalid observations are zero. Page size is known
geometry independently of allocator readiness. Configured UART information
can remain valid with fallback provenance while firmware UART data is
invalid. Installed-estimate validity additionally requires a valid revision.
With configured UART provenance 1, the configured and firmware rates agree;
provenance 2 accompanies an unavailable firmware rate under current startup
policy. Empty valid inventories differ from unavailable inventories.

STARTUP_ADDRESS contains an ARM-valid bool at offset 0, seven zero bytes
and the startup ARM base at offset 8 as u64, widened from u32. An invalid
observation has base zero. A valid base of zero is not unavailable. Combine
it with the immutable SUMMARY ARM size using checked full-width arithmetic.

Indexed requests contain u32 index at offset 0 and reserved u32 zero at 4.
Record replies contain:

| Offset | Encoding | Meaning |
| --- | --- | --- |
| 0 | u32 | PRESENT 0, END 1 or UNAVAILABLE 2 |
| 4 | u32 | Echoed requested index |
| 8 | u32 | Stable kind |
| 12 | Zero u32 | Reserved |
| 16/24 | Two u64 | Physical base and byte size |

Kinds are RAM bank 0, FDT header reservation 1, `/reserved-memory` 2,
OrgOS kernel 3, original FDT 4 and low page 5. Bank operations use kind 0;
FDT reservations use only 1/2; processed reservations use 1..5. Non-PRESENT
replies have zero kind/base/size. Unsupported or invalid source records
remain UNAVAILABLE rather than publishing an unrecognized kind or extent.

Inventories are compact arrays, with no hole records. For available
inventories, index below count retrieves PRESENT, index equal to count
returns END, and larger indices return EINVAL. Unavailable inventories
return UNAVAILABLE for indices within their static capacity. Indices above
capacity always return EINVAL after authority/shape/capacity validation.
Capacities are 16 banks, 64 FDT reservations and 67 processed reservations,
with build assertions against the authoritative subsystem definitions.

The transport first performs its unchanged size, selector, live caller and
controlled-copy checks. Within the handler, precedence is APPLICATION
eligibility, recognized operation, required domain grant, exact request
shape/reserved fields, reply capacity, then index bounds/observation.
Unknown operations, including high-bit variants, return ENOSYS. Bad shapes
or indices return EINVAL; insufficient reply capacity returns ENOBUFS.
Errors have zero reply length and modify no reply storage. Successful
unavailable observations use OK plus validity/result tags, not transport
errors. Advertised reply capacity may exceed the exact returned size.

## Public client and commands

`orgos_memory_get_summary()` returns a typed summary, with observation
validity separate from call status. `orgos_memory_get_startup_address()`
returns a separately tagged authorized base. Four explicit indexed getters
retrieve FDT banks/reservations and processed banks/reservations. The client
performs one call without printing, retries, allocation or console coupling.

Every result has `call.status` and `call.bad_reply`. A transport/service
error retains its status with bad_reply false; malformed transport results,
reply sizes, flags, reserved bytes, provenance, bounds or accounting produce
EINVAL with bad_reply true and zero result data. A successful unavailable
observation remains OK, distinguishable from both error classes. Check call
status before using result fields.

The EL0 commands are `memory`, `fdt memory`, `physmem` and `page`. They use
the client and checked formatter, label observation sources and restriction,
and stop traversal on failures. Counts bound iteration; an explicit END
query confirms termination. Every record request and staged 128-byte output
flush supplies ordinary syscall suspensions, retaining foreground servicing
and execution-watchdog behavior.

FDT metadata/DMA observations use the system service in EL0. Trusted boot
output is independent of the application. Allocator/mapping/copy diagnostics
use [fixed development procedures](development-diagnostics.md); their
host models do not establish physical hardware execution.

The kernel direct map accepts the same exact 4 KiB bank geometry as
the page allocator. Complete 2 MiB spans use block mappings and partial
spans use deduplicated L3 page tables; bank lengths and accounting are not
rounded. Existing reservations still exclude allocation and do not create
RAM where the inventory contains a hole. The
[address-space contract](address-spaces.md)
defines bounds, capacity and mapping/allocator responsibilities.


## User allocation accounting

The factory derives user-page totals from its authoritative acquisition
ledgers, independently of descriptions and retained historical addresses.
Process lifetime distinguishes live and retained backing; uncertain and
partial release remains quarantined. Scoped unadmitted diagnostic backing
has its own category. The four categories are disjoint and sum to total
user pages, itself a subset of the allocator's allocated pages. Invalid
ledger/accounting observations have zero counts and an explicit false
validity flag. No address or factory reference is exposed by these totals.

Permanent reservation, embedded shared storage and fixed process/factory
record-storage sizes remain separately visible. The metadata field covers
process/factory records and the creation transaction, not unrelated kernel
or subsystem metadata. The latter two are subsets of
permanent storage and must not be added to it. All dynamic storage is
counted only through allocator pages. `memory` and `page` show these totals;
`process` shows exact-instance allocation/lifetime state. Ordinary idle
boot has no user allocations. See [dynamic user-space
acceptance](dynamic-user-spaces.md) for creation, retained termination,
quarantine and destruction checks.
