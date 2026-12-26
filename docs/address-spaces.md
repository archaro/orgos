# Address spaces and address contracts

The fixed higher-half [kernel](higher-half-kernel.md) uses TTBR1 for all
ordinary EL1 memory. TTBR0 selects an empty idle root or an exact
process-owned factory root. Development retains separate static roots for
the serial EL0 diagnostic. Roots are physically distinct, sealed before
activation and never edited while admitted. The [space
factory](user-space-factory.md) constructs and releases the private
allocator-backed spaces used by ordinary processes. There is no general
scheduler or virtual-memory manager.

## Mapping descriptions and static ownership

`kernel_layout_t` describes permanent physical sections and linked
reservations. It records the two static stacks and writable extents as
reservations, without selecting a process image or defining user mappings.
The complete image end comes from `__image_phys_end`; it is not inferred
from a particular writable extent. Upper-map construction and validation
retain section ordering, complete RAM coverage and exact permissions.

`user_space_t` binds one address-space object to its selected immutable
image, private physical extents and high aliases, registered table storage,
and diagnostic mapping policy. Root identity is the first registered
table's physical address. The five-table hierarchy is unchanged.

`user_space.c` owns static provisioning. Independent linker symbols and
fixed C storage anchor each owner's stack, writable pages, table pages,
references and space object. Descriptions are populated once at boot and
borrowed read-only afterward. Validation rejects substituted peer storage,
incorrect aliases or physical extents, foreign image descriptors and
incorrect table/root registration, even when supplied fields and actual
leaf descriptors agree with one another. These linked anchors apply to the
separate development serial roots. Ordinary process backing instead has
independent allocator-ledger provenance; see [process
creation](application-admission.md). Neither kind grants authority to
arbitrary RAM or supplied descriptions.

`kernel_user_build()` and `kernel_user_valid()` consume that description.
The validator derives every expected entry independently from trusted
image, layout and backing facts, including zero entries. Mutable mapping
operations remain limited to BUILDING spaces. The existing full-audit,
activation and synchronous-claim boundaries are retained; ownership
metadata is rechecked without retaining a validation token.

The context owner pins the authoritative description. Controlled copies
use its validated aliases and image regions. Instruction checks use its
image and diagnostic mapping policy; mapped diagnostic code never grants
diagnostic SVC authority. Stack probes take explicit selected and peer
descriptions, verify the selected root and hardware translations, and
check both physical aliases are absent. They never infer an owner or peer
from a physical address. Fixed diagnostics inspect backing directly
through these descriptions; there is no parallel slot-based backing API.

## Retained observations

IRQ, fault and timeout evidence is captured by value under authoritative
execution ownership. Historical reads do not resolve old root PAs or
consult current user descriptions, tables, backing or image metadata.
The [execution evidence contract](execution-evidence.md) defines exact
attribution, validation, bounded retention and finalization before future
space destruction. Static provisioning and live mapping validation remain
independent requirements. Factory destruction preserves evidence
finalization and independent resource-reclamation requirements.

## Meanings

| Value | Contract |
| --- | --- |
| Kernel VA / C pointer | High-linked object or checked high mapping |
| User VA | Lower address interpreted through the selected user root |
| `paddr_t` | CPU physical address; allocator, tables and reservations |
| PCIe/DMA bus address | Device-visible address from PCIe translation |

These meanings are independent even when two numeric values happen to
match. `kernel_address.c` provides narrow checked conversions:

- RAM: PA below 8 GiB, excluding the peripheral hole
  `[0xfc000000, 0x100000000)`, maps to kernel base + PA.
- Device: only `[0xfc000000, 0x100000000)` and the established PCIe
  `[0x600000000, 0x604000000)` window map through the Device helper.
- Reverse RAM conversion accepts only the complete, nonempty known
  direct-map extent. Low, unrelated high, Device and overflowing ranges
  are rejected. It is not arbitrary subtraction from any high pointer.

Conversions validate representable ranges; they do not prove installed
RAM or ownership. FDT/physical inventory and allocator policy establish
those separately. Final upper tables map discovered, nonoverlapping RAM
banks with 4 KiB-aligned bases and sizes. Complete ordinary 2 MiB spans
use L2 blocks; partial spans use L3 pages without mapping holes or rounding
banks. Protected 4 KiB pages cover the linked image end rounded up to
2 MiB. The supported exclusive image end is 16 MiB; only the actual
linked reservation is excluded from allocation. Table CPU pointers
are distinct from PAs written into descriptors. Runtime registration
checks bind the two representations exactly.

## Permissions

| Mapping | EL1 | EL0 |
| --- | --- | --- |
| High kernel text | RO executable | Denied, UXN |
| High rodata / bootstrap prefix / user-code alias | RO/XN | Denied |
| High RAM data, BSS, stack and table storage | RW/XN | Denied |
| High peripheral and PCIe Device windows | RW/XN | Denied |
| Idle TTBR0 | Empty | Empty |
| User TTBR0 code page at its low linked VA | RO/PXN | RO executable |
| User TTBR0 stack at `0x800000000` | RW/XN | RW/XN |
| User application text | RO/PXN | RO executable |
| User application constants | RO/XN | RO/XN |
| User application private data/BSS | RW/XN | RW/XN |

Diagnostic and application code/constants are shared. Application data and
stack VAs are common but resolve to the owner's private physical backing.
The own and peer physical data/stack addresses
are absent from both user roots. Kernel data at its low PA is absent,
so the diagnostic kernel-data read produces a translation fault. The
application template has no user mapping. Unused text capacity and the
stack guard stay unmapped. See [embedded images](userspace-images.md). The
high kernel alias remains privileged. Code writes and stack execution
produce permission faults. Arbitrary faults are not recoverable.

Trusted foreground code uses [controlled user-memory copies](user-memory.md)
for READY/YIELDED/SYSCALL contexts. Diagnostic workloads admit only stack
buffers. Application workloads also admit private data/BSS in both
directions and actual constants for reads; executable text and immutable
padding remain rejected. Context identity selects high backing after full
single-region validation; no user-root activation or user-VA dereference
is required. Inactive contexts remain rejected despite reserved backing.

[Copied IPC](ipc.md) validates both buffers under that foreground ownership
contract and stages the complete request before dispatch to an EL1 endpoint.
Endpoints receive only kernel buffers; IPC adds no mappings or root switches.

## Firmware, allocation and DMA

The FDT descriptor records PAs. Firmware input and private-copy parsing
use explicit high RAM aliases; relocation writes directly to high BSS
and records its checked PA. Reservations compare physical extents.
The entire physical image, table pages and reserved stack backing are
excluded from allocation. Page and contiguous-run diagnostics convert
allocated PAs into high RAM pointers before accessing their bytes.

Firmware mailbox messages reside in a dedicated aligned high buffer.
Requests contain its checked 32-bit physical address, while cache
maintenance operates on the CPU VA. A response timeout or failure to
reacquire the completed buffer quarantines it for the rest of the boot.
Every later property query rejects the request before writing any buffer
bytes, since firmware ownership may still be outstanding.

MMIO helpers accept physical register numbers and produce high Device
pointers. This applies to word accesses, PCI configuration halfwords and
GIC byte registers. xHCI and PCIe MMIO register addresses are CPU physical
addresses; hardware DMA fields use device bus addresses, not kernel
pointers.

DMA allocations retain separate CPU VA, CPU PA and device bus address.
Only the CPU VA is used for memset and cache maintenance; hardware
receives the translated bus address. Allocations have explicit ownership,
rounded extents and release rules; uncertain transfers require quarantine.
The PCIe inbound BAR2 aperture is 4 GiB; the software allocation ceiling is
3 GiB.

DMA has been tested extensively on the supported Raspberry Pi 4B fixture,
including sampled high-address transfers, ownership/reclamation and
sustained bidirectional USB-MIDI traffic.

See [console diagnostics](testing.md),
[context ownership](el0-contexts.md) and the implementation in
[`kernel_address.c`](../src/kernel_address.c),
[`kernel_map.c`](../src/kernel_map.c), [`mmu.c`](../src/mmu.c) and
[`dma.c`](../src/dma.c).

## RAM boundaries and allocator consistency

RAM banks must be nonempty, page aligned, nonoverlapping, nonoverflowing,
below 8 GiB and outside the peripheral Device window. Bank order need not
be sorted. Adjacent banks can jointly cover a whole block; disjoint
fragments within one block share a single L3 table with absent holes.
A fragment inside the protected image prefix uses that prefix's existing
L3 table and retains section permissions. The entire linked kernel must
be covered by the RAM union. All active table backing is inside its BSS.

Each bank contributes at most two partial block boundaries. With the
16-bank inventory limit, final storage reserves 32 additional L3 pages;
only distinct partial blocks outside the protected prefix activate them.
No early table comes from the physical allocator. See
[table capacity](protected-image.md) for reservations and active counts.
The structural auditor derives expected coverage from the RAM inventory
and permissions from the linked layout, rather than accepting arbitrary
builder-produced descriptors as the expected map.

The page allocator retains exact page-aligned bank bounds and firmware,
low-page, FDT and linked-image exclusions. It never allocates holes or a
page beyond a bank. Adjacent inventory records remain separate allocator
banks; allocation runs need not cross them even if the direct map can use
one block for their union. RAM reservations remain mapped where RAM exists;
being mapped does not imply being allocatable. DMA obtains claimed pages
through that allocator and keeps its existing bus translation and ownership
checks. Address conversion alone still proves neither RAM nor ownership.
