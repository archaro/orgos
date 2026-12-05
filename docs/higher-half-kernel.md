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
| `.boot_tables` | Low | Same, NOLOAD | RW, 21 reserved pages |
| `.text` | Base + PA | Explicit LMA | RX |
| `.el0_text` | Low PA | Same | RX |
| `.rodata` | Base + PA | Explicit LMA | R |
| `.data` | Base + PA | Explicit LMA | RW |
| `.bss`, `.stack`, `.user_stacks`, `.user_data` | Base + PA | NOLOAD | RW |

ELF flags describe load segments; page-table permissions are stricter.
The low bootstrap mapping is retired before C entry; its high alias and
the high alias of user code are RO/XN. User code is executable only at EL0
under a user root. See [page permissions](address-spaces.md#permissions).

Kernel BSS, the kernel stack and user stack backing share the writable
data segment; bootstrap tables have their own low RW segment. The two
private application data pages and two user stack backing pages are
distinct reservations, accessed by the kernel
through high pointers and mapped at a common user VA in separate roots.
The entire physical image, including NOLOAD storage, must end at or
below 16 MiB. Active protected coverage rounds that end up to a 2 MiB
boundary; the capacity is not an allocator reservation. Vector alignment is 2048 bytes with sixteen 128-byte slots.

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

## Boot memory report

Before `Console ready.`, boot prints code used, data used, total linked
use, the image reservation, runtime page allocations and total allocated
RAM. Values are exact bytes.

Code includes bootstrap, EL1 text and the shared EL0 diagnostic code.
Actual embedded application instructions also count as code, once.
Data includes read-only constants, initialized data, BSS, bootstrap tables,
and full EL1/private stack capacity. Linker content boundaries exclude
trailing section page padding but include alignment inside each section.
Application private data pages count at full capacity. Embedded immutable
page padding is reservation overhead, not executable content; the boot
report prints those capacities separately. These are linked storage
requirements, not live stack or buffer usage.

The image reservation is the physical extent from `__image_phys_start` to
`__image_phys_end`, including section padding and NOLOAD storage. Runtime
allocation is the page allocator's allocated-page count times page size;
all such allocations belong to kernel services. Total allocated RAM is
image reservation plus runtime allocation. Firmware reservations, free
memory and merely mapped RAM are excluded.

The snapshot follows USB startup, even when USB startup is incomplete.
Downstream USB enumeration and later allocations happen in the foreground,
so later `page` statistics can differ. No extra RAM is allocated to produce
the report. `__kernel_code_bytes` and `__kernel_data_bytes` are absolute
linker counts; their numeric values are not dereferenced as pointers.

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
compiler tail-call assumption. The bootstrap identity page is absent during
high kernel execution.

High C validates and copies the FDT into private high BSS, inventories
actual RAM and reservations, then builds complete inactive final tables.
Only discovered RAM banks are admitted to the final map. The provisional
TTBR1 is replaced with the sealed final hierarchy. Every live code,
data, vector and stack page keeps its PA and cacheability. Active tables
are never cleared or edited. Bootstrap storage remains reserved, with
its high alias RO/XN; it is not recycled or used as a runtime service.

## Normal operation

The final upper hierarchy has eighteen reserved pages, with exactly
`10 + ceil(image_end / 2 MiB)` registered. Its inactive L3 capacity is
zero and unlinked. Bootstrap upper capacity is also eighteen pages, plus
three temporary lower pages. Each user root has
five independent pages, including application leaves in the stack L3. The
idle lower root is a separate empty page.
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

## Build and validation

`make` compiles `src/*.c` and `src/*.S`, links
`obj/acceptance/kernel8.elf` using
`link.ld`, then converts it to `kernel8.img`. Compiler warnings, C layout
assertions and linker bounds remain enabled. The linker requires the
firmware entry at `0x80000`, a one-page bootstrap and user-code page,
2048-byte-aligned vectors and a physical image within the shared 16 MiB
capacity. The preprocessed script also checks table extents and section
ordering; see [protected image capacity](protected-image.md).

The [build guide](testing.md) describes the current commands
and validation checks. Physical boot, IRQ timing, DMA integrity and USB/MIDI
behaviour require Pi validation through the [acceptance
procedure](higher-half-testing.md).

## EL0 code and data placement

The fixed EL0 workloads are assembly in `.el0.text`, sharing one read-only
executable page. Ordinary GNU17 C functions link into high kernel `.text`;
constants, jump tables, `.data`, `.bss` and referenced helpers also normally
have privileged high addresses. Placing a function alone in `.el0.text`
does not make an independently compiled C application runnable at EL0.
Every instruction and referenced object would need suitable placement and
user permissions, including compiler-generated references and helpers.

The current kernel build uses static, non-PIC/non-PIE linking without
runtime relocation. An [independent application build](userspace-images.md)
provides a fixed userspace linker layout, checked payload and metadata.
The kernel embeds the payload in rodata and maps it in both sealed roots.
Trusted application admission, default NOP diagnostics and independent C
[execution acceptance](application-execution.md) are available; see also
[admission](application-admission.md). [Reusable startup](
application-startup.md) supports ordinary main() and typed syscall/IPC
wrappers, without a general application loader. The existing
diagnostics' private writable page must accommodate their data, buffers and
stack; ordinary high globals are not user storage.
Diagnostic code constants still need copying into that private page before
IPC user-copy admission. Applications may use their actual constants and
private data directly through [controlled copies](user-memory.md).
These are application-enabling constraints, not facilities supplied by the
diagnostic execution model.

## Image and diagnostic resource bounds

The following table preserves historical Cortex-A72 GNU17 `-O2` image
measurements. Its physical addresses and headroom are not current. Current
capacity and acceptance are in [protected image capacity](protected-image.md).
Sizes are
bytes unless specified. Recheck them when executable or static data changes
using the linker map, `nm`, `readelf`, object `size -A` and compiler
`-fstack-usage` output; section padding is not occupied instruction space.

| Resource | Historical measurement or unchanged invariant |
| --- | --- |
| Firmware entry | PA `0x80000` |
| Physical image end, exclusive | `0x1fd000`; limit `0x200000` |
| Physical mapping headroom | 12288 bytes to the image limit |
| Kernel VMA minus physical address | `0xffffff8000000000` |
| Exception vectors | VA `0xffffff800008f800`, 2048-byte aligned |
| Shared EL0 executable page | PA/VA `0xda000`, 4096 bytes |
| Occupied EL0 input extent | 1976; 2120 bytes remaining |
| IPC client instructions | 804 bytes within the shared extent |
| Permanent EL1 stack | 16384 bytes, reserved NOLOAD |
| Private stacks | Two distinct 4096-byte NOLOAD reservations |
| Private application data | Two additional 4096-byte NOLOAD pages |
| Embedded application payload | 8200 bytes, including immutable padding |
| Application text backing | PA `0xec000..0xed000`; 1152 content bytes |
| Application constant backing | PA `0xed000..0xee000`; 16 content bytes |
| Application template | PA `0xee000..0xee008`; not user mapped |
| IPC automatic staging arrays | 256 request + 256 reply bytes |
| IPC transfer compiler frame | 640; checked wrapper 64; public call 80 |
| Largest integration C frame | 1360; step 1056; entry helper 1024 |
| Application IPC-buffer diagnostic frame | 1488 |
| C execution diagnostic service frame | 4704 |
| User-memory diagnostic BSS | 21456 |
| Syscall diagnostic BSS | 5952 |
| Transport diagnostic BSS | 21128 |
| Integration diagnostic BSS | 13760 |
| Application admission diagnostic BSS | 17368 |

The user-memory, syscall, transport and integration diagnostic BSS
sections total 62296 bytes; admission diagnostics add 17368 bytes. These
exclude read-only tables/strings and inter-object linker alignment. Integration
vectors additionally occupy 1984 bytes of read-only data. They are fixed
image storage, not allocator leaks. Compiler frame sizes include spills
and alignment; they are per-function values, not a measured whole-call-chain
or interrupt stack high-water mark. IPC staging does not allocate pages.

The ELF has six LOAD segments with RX, RW or R permissions and no writable
executable segment or remaining relocations. Bootstrap, executable page,
private pages and stack retain their existing reservations and linker
assertions. ELF permissions complement the runtime MMU checks; static
inspection does not establish that hardware has exercised those mappings.
