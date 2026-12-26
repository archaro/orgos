# Protected physical image capacity

Production retains the reserved low diagnostic-code page for stable physical
layout, but it contains no test payload and has no EL0 executable leaf.
Development firmware supplies and maps the fixed payloads. Both expected
leaf policies are checked on every full audit; no validation call or
permission boundary is bypassed. The shared EL0 return-integrity checker
belongs to the production context-switch assembly. See the
[development catalogue](development-diagnostics.md) for source isolation.

The maximum exclusive physical image end is `0x01000000` (16 MiB).
Firmware entry remains PA `0x80000`. The complete linked image includes
all NOLOAD storage and statically reserved translation-table capacity.
Only that actual reservation, plus existing firmware reservations, is
excluded from the page allocator. Neither the maximum capacity nor the
rounded protected mapping prefix is an allocator reservation.

## Capacity and linkage

`src/kernel_image_layout.h` is the authoritative assembly/C/linker capacity
contract. `Makefile` preprocesses `link.ld` into
`obj/FIRMWARE/CATALOG-BOOT/kernel.ld`, with an explicit header
dependency. Normal C/assembly dependency files track the same header. The
application linker layout and independent namespace are defined by the
application layout.

With a 4 KiB granule and 2 MiB L2 blocks:

```
N = (image_phys_end - 1) / block_size + 1
protected_end = N * block_size
E = distinct partial RAM blocks outside the protected prefix
active_upper_tables = 10 + N + E  (E <= 2 * 16)
```

C rejects zero or over-capacity ends before subtraction. Fixed table
backing contributes to the image before the linker derives N. Linker
observations and independent C calculations must agree. Assertions cover
maximum end, both table reservations, page alignment, physical section
ordering, firmware entry, vectors, stack capacities and diagnostic code.

| Storage | Reserved pages | Registered/linked upper tables |
| --- | ---:| ---:|
| Bootstrap upper | 18 | 10 + N |
| Temporary bootstrap lower | 3 | Three until retirement |
| Permanent upper | 50 | 10 + N + E |
| Both user roots | 10 | Five per root |
| Idle root | 1 | One empty root |

Eighty-two reserved pages occupy 335872 bytes. Bootstrap pages count
once through `.boot_tables`; permanent tables count once through BSS.
Unused protected and RAM-boundary L3 capacity is zero, reserved and
unlinked. Only active
permanent references are registered. Initialization checks inactive
bootstrap/permanent pages; ordinary masked audits inspect active topology
and reject unexpected references into inactive capacity.

## Bootstrap and permanent permissions

The physical bootstrap clears BSS and all bootstrap table storage before
use. It attaches N L3s over the existing provisional RAM structure and
populates each page of the protected prefix. The minimal lower mapping
still contains only the bootstrap executable page, retired by the first
high instructions. MAIR, TCR, SCTLR, barriers and cache assumptions remain.

High kernel text is privileged RO executable; rodata is RO/XN; writable
storage is RW/XN. The provisional diagnostic-code high alias retains its
existing RW/XN permission; the permanent alias is RO/XN before any EL0
execution. Bootstrap table aliases similarly retain their provisional
write access and permanent RO/XN protection. Sections crossing block
boundaries receive the same per-page policy on both sides.

Permanent construction accepts nonempty, nonoverlapping 4 KiB-aligned RAM
banks with the entire image covered by their union. It rejects overflow,
out-of-range banks and intersections with the fixed peripheral window.
Complete ordinary 2 MiB spans use L2 blocks. Partial leading/trailing
spans use L3 pages, sharing one table for fragments in the same block.
Adjacent records whose union fills a block use a block leaf. Protected
blocks keep their existing L3 identity and section permissions; their
boundary fragments never acquire a second conflicting registration.

There are at most two boundary blocks per bank, hence 32 extra L3 backing
pages for at most 16 banks. Deduplication, protected-prefix reuse and
complete unions can only reduce that bound. The limit lives in the shared
`memory_limits.h` contract used by FDT and assembly/C/linker capacity
headers. Both headers are explicit linker-script build dependencies.
Permanent storage is 10 base + 8 protected + 32 boundary pages (200 KiB).
Bootstrap storage remains 21 pages including its temporary lower hierarchy;
its pre-FDT provisional map is unchanged and is replaced after discovery.

No bank is rounded or truncated. Only firmware-described RAM pages and the
existing Device/PCIe windows are mapped in the final hierarchy. Holes remain
absent, including holes inside a protected block outside the actual image.
RAM after the image inside its last protected block remains privileged
RW/XN and may be allocated subject to reservations. No dynamic tables or
early allocator dependency are introduced.

Exact validation independently derives all expected links and leaves.
Root/table identities, pointer/PA binding, levels, counts, image ownership,
physical addresses, permissions, holes and unused descriptors are checked.
It is not replaced by sampled hardware translations.

## Early FDT collision guard

Before clearing BSS or tables, assembly preserves the firmware FDT PA in
x19. It requires a nonzero eight-byte-aligned address with the complete
40-byte header below `0xfc000000`. It reads big-endian magic and totalsize,
requires size 40 through 16 MiB, checks the complete extent by subtraction,
and rejects intersection with the complete linked image reservation.
Failure uses the existing masked `boot_halt` WFE loop, before UART setup.
No initialized BSS, stack frame, parser or allocator is required.

The firmware pointer remains a trusted pointer to accessible low RAM under
the existing BCM2711 entry contract. Numeric bounds do not establish actual
RAM-bank membership before discovery. Later complete FDT validation,
relocation and reservation handling remain defined by the application layout. Firmware loading may
already have destroyed overlapping bytes; this guard prevents subsequent
clearing and cannot recover previously overwritten data.

## User mappings

Each user root maps the dedicated diagnostic executable, occupied application
code/constants, private writable backing and stack. The diagnostic executable
keeps VA = PA, but its code L3 attaches at the L2 index containing that page.
Its leaf index is relative to that block. Only the intended diagnostic page
is mapped there. Application virtual addresses and immutable/private
mappings, empty idle TTBR0, controlled copies, syscalls, IPC and EXIT are
defined by the application layout.

The complete application capacity window ends at `0x80003c000`, inside the
existing user-window L3 coverage ending at `0x800200000`. Each context's
16 KiB writable extent is contiguous, page-aligned, private and RW/XN.
Exact lower validation derives a distinct expected physical leaf for each
page; missing, aliased, executable or additional leaves reject. Text and
constants map occupied rounded extents rather than their 128/32 KiB
capacities. Unused capacity does not consume immutable physical backing.

Stack probes bind the exact owner/peer reserved pages, full extents,
alignment and selected root, then verify the expected private translation
and absent aliases. Being a numerically valid RAM address is insufficient.

## Build boundaries

The preprocessed kernel linker script enforces the physical image maximum,
section ordering and table reservations. Boot checks FDT/image separation
before clearing storage. The permanent MMU validates complete registered
topology before admitting user execution. See [building](testing.md),
[address contracts](address-spaces.md) and [console diagnostics](console.md).

The runtime audit rebuilds its expected coverage from validated RAM on every
invocation. A call-local sorted union handles adjacency, and checked leaf
attribute encodings are reused only within that invocation. Upper-table
expectations are constructed in 64-word temporary chunks; every active
entry, including absent/reserved words, is compared exactly. Local scratch
is cleared with word stores; four-word comparisons preserve exact equality
without a branch for every descriptor. User-root
validation compares all mapped spans and all zero gaps separately. No audit
call site, root-switch check, mapping permission or bank restriction is
removed, and no validation proof is retained across calls. The temporary
upper-audit frame is 1328 bytes with the current AArch64 compiler, on the
existing 16 KiB kernel stack; application stack capacity is unchanged.
