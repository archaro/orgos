# Protected physical image capacity

The maximum exclusive physical image end is `0x01000000` (16 MiB).
Firmware entry remains PA `0x80000`. The complete linked image includes
all NOLOAD storage and statically reserved translation-table capacity.
Only that actual reservation, plus existing firmware reservations, is
excluded from the page allocator. Neither the maximum capacity nor the
rounded protected mapping prefix is an allocator reservation.

## Capacity and linkage

`src/kernel_image_layout.h` is the authoritative assembly/C/linker capacity
contract. `Makefile` preprocesses `link.ld` into
`obj/acceptance/kernel.ld`, with an
explicit header dependency. Normal C/assembly dependency files track the
same header. The application linker layout and independent namespace are
defined by the application layout.

With a 4 KiB granule and 2 MiB L2 blocks:

```
N = (image_phys_end - 1) / block_size + 1
protected_end = N * block_size
active_upper_tables = 10 + N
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
| Permanent upper | 18 | 10 + N |
| Both user roots | 10 | Five per root |
| Idle root | 1 | One empty root |

Fifty reserved pages occupy 204800 bytes. Bootstrap pages count
once through `.boot_tables`; permanent tables count once through BSS.
Unused protected L3 capacity is zero, reserved and unlinked. Only active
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

Permanent construction retains discovered, nonoverlapping 2 MiB-aligned
RAM banks and a continuous bank containing the image. It maps only RAM
pages within the protected prefix, ordinary RAM blocks outside it, and
the existing Device/PCIe windows. Holes remain absent. RAM after the image
inside the last protected block is normal privileged RW/XN and may be
allocated. No dynamic tables or new bank geometry are introduced.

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

## User mappings and fault expectations

Each user root retains exactly five pages. The diagnostic executable keeps
VA = PA, but its code L3 attaches at the L2 index containing that page.
Its leaf index is relative to that block. Only the intended diagnostic page
is mapped there. Application virtual addresses and immutable/private
mappings, empty idle TTBR0, controlled copies, syscalls, IPC and EXIT are
defined by the application layout.

Stack probes bind the exact owner/peer reserved pages, full extents,
alignment and selected root, then verify the expected private translation
and absent aliases. Being a numerically valid RAM address is insufficient.

`kernel_user_alias_fault()` derives low-alias expectations only from linked
diagnostic bounds, independently of the tables under test. An absent alias
inside the diagnostic block requires FSC 7; elsewhere below 1 GiB requires
FSC 6. The diagnostic page itself is not an absent alias. The stack guard
retains FSC 5; mapped-page permission cases retain FSC 15. Verifiers retain
exact class, instruction, direction, FAR, ownership, peer and root checks.
General console classification distinguishes translation from permission
faults without replacing these precise per-test expectations.

## Build boundaries

The preprocessed kernel linker script enforces the physical image maximum,
section ordering and table reservations. Boot checks FDT/image separation
before clearing storage. The permanent MMU validates complete registered
topology before admitting user execution. See [building](testing.md),
[address contracts](address-spaces.md) and [console diagnostics](console.md).
