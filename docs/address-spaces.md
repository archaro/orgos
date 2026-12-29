# Memory, address spaces and DMA

The FDT supplies RAM banks and reservations. The physical inventory retains
holes and firmware/device reservations. The page allocator uses 4096-byte
pages and excludes the complete linked image reservation, not the entire
16 MiB protected-image capacity. Raw image size excludes NOLOAD storage and
must not be used as the reservation size.

With 4 KiB translation granules, the permanent upper map uses block entries
for complete ordinary RAM spans and page tables for protected sections and
partial RAM boundaries. Kernel text is privileged RO/executable; constants
are RO/XN; writable storage and RAM aliases are RW/XN. Device mappings use
Device attributes. CPU VA, physical PA and PCIe bus addresses are distinct.
Use checked conversion helpers rather than pointer casts as authority.

## Table ownership

Permanent table backing reserves 18 bootstrap upper pages, three temporary
bootstrap lower pages, fifty permanent upper pages and one idle-root page:
72 pages, or 294912 bytes. Only required tables are linked. Unused reserved
table capacity remains zero. These bytes are already part of the kernel's
linked reservation and are not an additional allocator charge.

Each occupied user space separately allocates five table pages, four data
pages and one stack page. The factory ledger owns those ten pages. Mappings
use the selected image's occupied text/constants, initialized-data template,
private writable backing and guarded stack. Development may map fixed
architectural payloads; production has no executable diagnostic leaf.
See [process ownership](el0-contexts.md).

The current root registry contains idle plus occupied factory hierarchies.
Selection checks exact ownership and hardware root consistency. Destruction
withdraws the registration and invalidates translations before physical
pages can be released. Full audits check topology, aliases, extents and
permissions independently of sampled hardware translation probes.

## DMA

PCIe BAR2 provides a 4 GiB inbound aperture. Software DMA allocations have
a fixed 3 GiB ceiling and must also satisfy actual RAM and reservation
constraints. Checked translations reject zero length, overflow, invalid
extents and unsupported bus geometry.

A DMA buffer has an explicit CPU/device owner and transfer direction.
Publication cleans or invalidates the appropriate cache lines and uses
barriers before a doorbell. Completion validates the original waiter/TD
and transfer status before CPU ownership can return. Timeout, disconnect
and software gate closure do not prove that DMA has stopped. Uncertain
resources stay retained or quarantined until the native release gate has
definitive evidence. Never free/retry them merely to regain capacity.

Implementation: [FDT](../src/fdt.c), [inventory](../src/physmem.c),
[allocator](../src/page.c), [MMU](../src/mmu.c),
[table construction](../src/kernel_map.c), [DMA](../src/dma.c) and
[cache operations](../src/cache.c). `memory`, `physmem`, `page` and `kmap`
provide ordinary console observations.
