# Allocator-backed user spaces

The kernel has a bounded construction owner sized by `PROCESS_CAPACITY`,
normally four spaces. Each explicitly selects an immutable canonical
catalogue image and uses the same canonical user layout as the linked
development serial-test spaces. Each runtime space owns ten physical pages
from the page allocator: one contiguous four-page writable run, one stack
page and five separately acquired table pages. Metadata remains in fixed
kernel storage. Registration does not create a process or grant execution,
terminal, service or device authority.

Ordinary processes and console supervision own factory spaces through exact
process attachments. Only the separate development serial diagnostic uses
linked backing. Process and factory capacity use the same configured limit.
The immutable catalogue contains one or two independently linked images.

## References, borrows and publication

`user_space_create(application, contents, created)` requires a canonical
catalogue entry, selects APPLICATION template data or the development-only
zero-data DIAGNOSTIC contract, and returns a `user_space_ref_t`: metadata
slot and a boot-unique nonzero generation. Outputs change only on success.
Generation exhaustion rejects creation; failed unpublished candidates
consume no process identity or published factory generation.

`user_space_borrow()` creates one scoped read-only metadata borrow per
unattached space. A process attachment refuses outstanding borrows and
prevents diagnostic borrowing, external return and external destruction.
Its handle contains the exact owner, an independently nonrepeating borrow
token and the canonical description pointer. Returning a borrow requires
the exact token, idle execution and an inactive space. Reusing a metadata
slot or taking another borrow of the same generation cannot make an old
borrow valid. Raw runtime metadata pointers do not authorize root
selection; `mmu_activate_address_space()` accepts only permanent roots.
`mmu_activate_borrowed_space()` checks the whole borrow and foreground
quiescence before using the existing root-switch mechanism.

References are trusted kernel management values, not public process
capabilities. No syscall or console operation accepts caller-selected
factory construction, mapping or destruction requests. Callers must not
retain or dereference a borrowed pointer after returning it.

The construction transaction is unpublished until complete. It acquires
all resources, validates ownership and aliases, clears private data/stack once,
restores application data only under APPLICATION initialization, and
prepares stable table
references, and calls the existing init/link/map/seal builder. It then
runs the exact independent policy audit and registration preflight.
Only successful registration publishes the new factory reference.

## Allocation ledger

Each successful acquisition is immediately recorded in a private seven-
entry ledger. The ledger records PA and acquisition length independently
of the candidate description, table references and built descriptors.
Brief IRQ masking makes ledger-entry publication atomic to kernel
observers. No physical contents are accessed until complete extents and
all aliases are validated.

`page_allocation_valid()` observes that the whole aligned run lies in one
actual allocator RAM bank and every page is currently allocated and
unavailable. It proves allocation state, not ownership. The independent
factory ledger establishes which acquisition belongs to this owner.
Reservations remain unavailable through the existing allocator. Factory
validation also excludes the complete permanent kernel reservation and
both static private reservations, rejects duplicate or overlapping ledger
entries, and checks all other live factory ledgers.

Trusted aliases are derived from ledger PAs, checked for alignment and
complete extent, and converted back to the identical PA before access. The
private factory record independently retains the selected catalogue entry.
The description must point to that exact canonical image; substituting a
different valid catalogue image rejects. Description fields and table
references must match independently derived aliases and allocations.
Self-consistent peer backing or forged mapping metadata is insufficient,
even if its pages are allocated. Runtime table pages need not be physically
contiguous.

Recoverable allocation, alias, construction, validation or registration
failure releases the acquired ledger in reverse order. Cleanup never
uses possibly malformed candidate fields to decide what to free. The
candidate metadata is invalidated before release and cleared last.
Rollback rechecks that the candidate is unregistered, actual idle
execution remains valid and no attachment/borrow can reach it. Unexpected
hardware selection quarantines all candidate pages instead of freeing
potentially reachable tables. Existing mappings, processes, registered
roots and allocator accounting remain unchanged on recoverable failure;
the allocator search cursor need not be restored.

## Registered root set and validation

The dense root registry contains idle and occupied factory spaces.
Production registry capacity is idle plus process capacity, normally five
roots. Development adds its two permanent serial-test roots, normally
seven. Each user entry retains its canonical owner and exact generation.
Only occupied entries are scanned. Boot initializes permanent entries
before structural validation; hardware publication and external registry
access follow successful checks. Registration validates ownership, complete
sealed mappings, stable metadata and distinct object/root identity before
publication. Duplicate registration, foreign descriptions, duplicate roots
and malformed hierarchies reject without changing selection or registration
state.

Every established full-audit boundary still validates the permanent
upper/idle environment and every registered user hierarchy. The same
builder-independent expected descriptor comparisons, zero holes,
permissions, absent aliases and guards remain in force. Static spaces
retain linker/storage provenance; runtime spaces add allocator and ledger
provenance. Production runtime mappings exclude diagnostic executable
leaves; production contains no static application hierarchies.

The narrower already-audited synchronous-claim check still validates live
hardware/root correspondence and every registered owner's metadata,
without caching a mapping proof or replacing completion's full audit.
Root activation retains pre-write and post-write full checks and the
existing fatal post-write invariant path. Runtime selection rejects
execution transitions and active service claims.

With no runtime spaces, production audits only idle/upper mappings;
development also audits its two serial-test hierarchies. Normal production
console execution registers one occupied user hierarchy. Each additional
runtime owner adds a five-page hierarchy (2,560 descriptor words), exact
process/generation checks, allocation-bit/alias and cross-ledger checks.
Ledger exclusivity has bounded pairwise cost across seven acquisitions per
runtime owner. No validation frequency is reduced and no proof is cached
across established boundaries. See [process
acceptance](process-creation-testing.md) for occupancy-matched target
profiling.

Upper-map audit work also follows the linked reservation's protected-block
count. Record each linked image end and protected-block count when
comparing selections. Crossing a 2 MiB reservation boundary adds a
protected L3 page (512 descriptor words) independently of the runtime
registered set. Include this count when comparing firmware timing and
footprint.

## Destruction and reuse

`user_space_destroy()` checks the exact generation, no borrow or process
attachment, foreground quiescence, actual idle TTBR0 and inactive state.
The private process destruction path instead requires the process owner's
exact release authorization. This accepts only a terminated/reclaimed
process with finalized evidence, or its unpublished creation candidate.
`el0_context_space_attached()` includes terminated and quarantined records.
Attachment persists throughout release; there is no intermediate detach
state that another caller can exploit.

Ownership, complete mappings and live MMU state are preflighted before
irreversible work. The owner then enters RETIRING, removing borrow
eligibility. Registry removal withdraws selection eligibility before
unconditionally running the existing sequence:

```text
DSB SY; write idle TTBR0; ISB; TLBI VMALLE1; DSB SY; ISB
```

This runs even when idle TTBR0 was already selected. Post-invalidation
hardware/full-registry validation must succeed before release. An inactive
root alone does not establish that old TLB or walk-cache state is gone.
The sequence uses the existing single-core, no-ASID EL1 regime. See
[Arm's memory-management guide][arm-mmu] for ordering and invalidation
requirements.

[arm-mmu]: https://developer.arm.com/documentation/101811/0106

After invalidation, description/object/table-reference pointers are
cleared, exact ledger acquisitions are freed in reverse order, and the
metadata record is cleared last. IRQ masking protects this bounded
metadata/release transaction from partial observations. CPU-only private
pages use coherent WB aliases and the existing WB/shareable table walks.
New backing and table contents are written before the root-switch DSB.
No DMA cache invalidation is applied to dirty private data. Shared immutable
code is unchanged, and no private executable code is generated.

Ordinary eligibility refusal returns REJECTED without mutation. Ownership
or unexpected release failure returns CORRUPT, never successful
reclamation. A partially released record is quarantined with its remaining
ledger; it cannot be borrowed, selected or recycled. Unexpected failed
post-invalidation hardware checks use the existing kernel fatal path.
There is no speculative recovery that might release reachable pages.

Historical [execution evidence](execution-evidence.md) remains copied
values, independent of returned/reused table or backing pages. Factory
registration and historical records do not pin one another.

## Process attachment

The [process owner](application-admission.md) retains the exact factory
reference and canonical description. The factory records the matching
process reference solely as its resource attachment. Process liveness,
frames, termination and resource reclamation remain in their existing
owners. Process execution cannot use a diagnostic borrow or raw runtime
pointer as selection authority. Destruction keeps the process record until
complete factory success, and corruption prevents later reuse.

## Verification

The native application-runtime suite links the production allocator,
factory, registry, builder, exact mapping validator and root-selection
logic against modeled hardware/PA aliases. It injects failure at each
acquisition and init/link/map/seal stage, both complete-mapping audits and
registration. It checks reverse rollback, unchanged outputs/process
sequence/accounting/registry/static backing, and rejects forged backing,
aliases, extents and table refs. It corrupts every runtime table word and
checks duplicate registrations/roots and active/borrowed/claimed/attached
destruction rejection.

Reuse tests repeatedly recycle the same metadata and PAs, reject old
references/borrows and preserve actual retained IRQ copies without live
MMU audits or released-space inspection. A second real allocator fixture
uses backing/table PAs above 4 GiB and verifies level-1 alias faults.
A production-mode fixture verifies construction, probes and reclamation
with diagnostic execution excluded. An injected partial-release invariant
failure deliberately retains eight owned pages rather than falsely
reporting reclaimed storage. Unexpected hardware selection during failed
registration separately retains all ten candidate pages. Successful and
recoverable cases restore their allocator baselines.

The fixed `space-factory` development procedure runs the actual factory,
allocator, registry and hardware AT probes without executing a process.
It selects two spaces, checks RX/RO/RW mappings, stack bounds, guards,
low/high private/table aliases, immutable sharing and static preservation.
Eight destroy/reconstruct rounds dirty and reinitialize private contents,
require root/private PA reuse, and require allocator-baseline restoration.
It reports elapsed microseconds for eight
full MMU audits with zero and two runtime spaces. These target observations
and ordinary foreground profiling are required to assess target overhead;
native results do not establish hardware timing, barriers or cache effects.
See the [physical acceptance schedule](user-space-factory-testing.md).

Compiler stack-usage files report individual frames, excluding callees and
measured total peaks. Large preservation snapshots reside in development
BSS, not the permanent 16 KiB execution stack or production firmware.
