# Fixed higher-half kernel

OrgOS links every ordinary EL1 instruction and object at its permanent
virtual address, `0xffffff8000000000 + PA`. The kernel uses TTBR1 for
code, constants, initialized data, BSS, its 16 KiB stack and Device MMIO.
TTBR0 has no privileged kernel identity map during normal operation.
There are no low service adapters or runtime pointer fixups.

This is a fixed-address, statically linked kernel. PIE, relocation,
KASLR, scheduling, ASIDs and dynamic process creation remain deferred.

## Loading and linking

Pi firmware loads `kernel8.img` at physical `0x80000`. ELF virtual
addresses do not determine raw-image offsets: bytes occur at
`physical load address - 0x80000`. `link.ld` describes six PT_LOADs,
with explicit permissions and page alignment:

| Region | VMA | Physical storage | ELF flags |
| --- | --- | --- | --- |
| `.bootstrap` | `0x80000` | Same | RX, one page |
| `.boot_tables` | Low | Same, NOLOAD | RW, fourteen pages |
| `.text` | Base + PA | Explicit LMA | RX |
| `.el0_text` | Low PA | Same | RX |
| `.rodata` | Base + PA | Explicit LMA | R |
| `.data` | Base + PA | Explicit LMA | RW |
| `.bss`, `.stack`, `.user_stacks` | Base + PA | NOLOAD | RW |

ELF flags describe load segments; page-table permissions are stricter.
The low bootstrap mapping is retired before C entry; its high alias and
the high alias of user code are RO/XN. User code is executable only at EL0
under a user root. See [page permissions](address-spaces.md#permissions).

Kernel BSS, the kernel stack and user stack backing share the writable
data segment; bootstrap tables have their own low RW segment. The two
user stack backing pages are distinct reservations, accessed by the kernel
through high pointers and mapped at a common user VA in separate roots.
The entire physical image, including NOLOAD storage, must end within
2 MiB. Vector alignment is 2048 bytes with sixteen 128-byte slots.

GNU's static large code model supports references from high C to the
intentional low user-code and explicit physical linker symbols. It uses
link-time-resolved addresses, without PIC, dynamic relocations, GOT,
PLT or a runtime loader. Ordinary calls and vector-to-C branches target
high-linked code. Initialized command and subsystem pointers are high
because their referenced objects and functions are high-linked.

`__image_phys_start/end` reserve the complete physical image. Ordinary
`__kernel_start/end`, text/data/BSS and stack symbols are virtual.
Physical linker contracts include `__image_phys_*`, `__bss_phys_*`,
`__stack_top_phys`, `__fdt_pointer_phys`, `__boot_upper_phys`,
`__idle_root_phys` and `__kernel_canary_phys`. They are numeric physical
addresses, not normal C pointers. The user-code bounds are intentional
low VAs; the kernel reads that code through a high RAM alias.

## One-way bootstrap

Only core 0 progresses. Other cores park. The assembly bootstrap expects
firmware entry at EL2 or EL1 with translation and caches disabled. It
establishes masked EL1h and checks 4 KiB granules and at least 36 physical
address bits.
Direct EL1 entry rejects already-enabled translation or caches. It uses
an initial physical SP but creates no C frame and makes no C calls.

It clears kernel BSS through physical bounds, stores the firmware FDT PA
in the backing of the high global, and constructs provisional tables.
These map the known BCM2711 RAM windows and existing Device windows;
physical RAM discovery is deliberately deferred to high C. The firmware
FDT is a trusted boot pointer, bounded below the peripheral region.
No physical allocation occurs under this provisional map.

The provisional upper map protects high text RX and rodata RO/XN. The
bootstrap's upper alias is RO/XN. A temporary lower hierarchy maps only
the bootstrap instruction page as privileged RX. After installing MAIR,
TCR, TTBRs and caches with barriers/TLB invalidation, assembly loads high
SP and VBAR, clears FP/LR, and branches to high `kernel_entry`.

The first high instructions select an already-zero, reserved TTBR0
root and invalidate stale translations before branching to high `main`.
There is no abandoned low frame, C automatic object, return address or
compiler tail-call assumption. The bootstrap identity page is now absent.

High C validates and copies the FDT into private high BSS, inventories
actual RAM and reservations, then builds complete inactive final tables.
Only discovered RAM banks are admitted to the final map. The provisional
TTBR1 is replaced with the sealed final hierarchy. Every live code,
data, vector and stack page keeps its PA and cacheability. Active tables
are never cleared or edited. Bootstrap storage remains reserved, with
its high alias RO/XN; it is not recycled or used as a runtime service.

## Normal operation

The final upper root has eleven reserved table pages. Each user root has
five independent pages. The idle lower root is a separate empty page.
All table descriptors and TTBR values contain PAs; software accesses
entries through registered high CPU pointers. Admission checks validate
both pointer/PA bindings and every expected descriptor, without retaining
redundant page-table snapshots.

Root switches hold DAIF, validate exact roots, MAIR/TCR/SCTLR, high VBAR,
EL1h, actual high PC/SP and stack translation, then write TTBR0 with
barriers and full EL1 TLB invalidation. A failed preflight does not write
hardware. A failed post-write check is fatal. TTBR1 never changes during
user switching. There is no fallback to privileged lower mappings.

The foreground loop directly calls high-linked USB, MIDI and console
services in the existing order. Function pointers, buffers and retained
subsystem state have normal high semantics. UART and MSI handlers retain
the existing acknowledgement and EOI paths.

See [address contracts](address-spaces.md),
[exceptions and returns](exceptions.md),
[EL0 contexts](el0-contexts.md) and
[Pi acceptance procedure](higher-half-testing.md).

## Verification

`make check` runs the existing host suite plus final address, mapping,
root ownership, distinct CPU/PA DMA and FDT, MMIO, handler, console and
probe tests. `tests/historical/` contains additional controller regression
fixtures exercised by `make check`; none of that source is linked into
the target. The production target consists of `src/*.c` and `src/*.S`.

`make` audits the complete ELF before objcopy, then compares all initialized
bytes and intentional gaps in the raw image. It checks load segments,
VMA/LMA, symbols, permissions, stack reservations, vectors, bootstrap
entry/retirement, direct branch regions, resolved linkage and initialized
command pointers/canaries. Mutation tests exercise rejection of corrupt
artifacts. `make audit` reruns these checks on the current artifacts.

Host simulation and image audits establish their stated contracts;
physical boot, IRQ timing, DMA integrity and USB/MIDI remain Pi tests.
Completed checks and hardware coverage are recorded in the
[validation record](higher-half-testing.md).
