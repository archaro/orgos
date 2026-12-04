# Independent userspace application images

`make userspace` builds a separately compiled and linked freestanding GNU17
diagnostic application. It produces a checked ELF, compact payload and
derived JSON metadata in `obj/userspace/`. The normal kernel build embeds
that checked payload and constructs its mappings in both sealed user roots.
Trusted [image-aware admission](application-admission.md) can execute it
through a default NOP suspension or the private
[execution acceptance protocol](application-execution.md). Reusable runtime
remains unimplemented. Normal [termination](application-termination.md) is
available through a separate private diagnostic mode.

## Build boundary

`userspace/entry.S` calls the C workload in `userspace/acceptance.c`.
The workload retains a non-inlined call, volatile automatic variables,
constant reads, initialised writable storage and BSS reads/writes.

Application objects and dependency files are separate from kernel objects.
The compiler uses Cortex-A72, GNU17, `-O2`, freestanding compilation,
no builtins, stack protector, PIC or PIE, general registers only, strict
alignment and the small code model. Unwind-table generation is disabled.
`-fstack-usage` retains C frame reports in `obj/userspace/*.su`.

The link passes only the two explicit application objects to GNU ld.
There are no implicit startup objects, standard libraries, libgcc, kernel
objects or kernel symbol exports. Compiler-generated support references
must resolve within those objects or fail the independent link. The
workload needs no support library. A later minimal userspace runtime must
provide any memory-operation helpers it requires independently of EL1.

Application compilation uses `-nostdinc` and an include directory containing
only staged copies of approved `src/syscall_abi.h` and `src/ipc_abi.h`. It does
not use
`-Isrc`. Local application headers remain available. The checker rejects
dependency files naming files in `src/`; the staged ABI headers are the
explicit exceptions to the source boundary. The layout header is consumed
separately by linker-script preprocessing, not application compilation.

The checker uses Python 3.9 or later and its standard library, with GNU
objcopy for payload generation. Normal kernel builds also require Python
because they validate their embedded input. GNU Make 4.3 or later supplies
grouped targets for publishing each generated artifact set exactly once.

## Authoritative layout

`src/el0_layout.h` defines all region addresses and capacities, including
the existing stack. The build preprocesses `userspace/application.ld.S`
with that header. The checker reads the resulting numeric layout contracts
and compares them with the ELF's linker symbols. There is no independent
address table in the checker.

| Region | Permitted VA range, end exclusive | Capacity |
| --- | --- | --- |
| Stack guard | `0x7fffff000..0x800000000` | 4 KiB |
| Stack | `0x800000000..0x800001000` | 4 KiB |
| Text | `0x800010000..0x800014000` | 16 KiB |
| Constants | `0x800014000..0x800015000` | 4 KiB |
| Data and BSS | `0x800015000..0x800016000` | 4 KiB |

Only the actual page-rounded text/constants extents are mapped; unused
text capacity remains unmapped. The private writable capacity is mapped
in full. The existing private stack remains 4 KiB. Stack-usage reports are
compiler frame estimates,
not measured whole-program or interrupt stack high-water marks. Application
and support assembly must also avoid FP/SIMD; no such context is saved.

## ELF and payload contract

The ELF is a little-endian AArch64 ET_EXEC with entry `acceptance_entry`.
Its three LOAD segments contain RX text, R constants and RW data/BSS.
Load addresses are compact payload offsets beginning at zero, not CPU
physical backing addresses. Runtime VMAs remain fixed independently of
the kernel's eventual physical placement.

`__app_text_start/end` and `__app_rodata_start/end` delimit logical content.
Their output sections extend to complete 4 KiB pages using zero padding.
The mapping extent is that rounded output section, while the capacity can
be larger. Entry must lie in actual text, not its final-page padding.
Both immutable sections and their payload offsets are page aligned.

The payload concatenates padded text, padded constants and exactly the
initialised-data bytes. Data/BSS share one permitted private writable
region. BSS is NOBITS and contributes no payload bytes. Alignment gaps
before BSS belong to the private region and must be cleared at admission.

The kernel link aligns the payload's base to 4 KiB and preserves
exclusive ownership of every mapped immutable page, including final-page
padding. No executable or constant backing page may contain unrelated
kernel objects or data-template bytes. The current payload already
separates these regions by complete pages. The payload is inside kernel
`.rodata`, protected RO/XN by both bootstrap and permanent upper mappings.

The linker rejects unknown orphan sections. It names GNU ld's synthetic
IPLT sections but asserts they remain empty. It discards only known
nonallocated compiler comments and the GNU-stack annotation. Unexpected
allocated sections, unwind tables, GOT/PLT, TLS and dynamic-linking inputs
are not silently discarded.

## Published artifacts and validation

| Path below `obj/userspace/` | Meaning |
| --- | --- |
| `application.elf` | Validated independent ELF for inspection |
| `application.bin` | Validated compact payload |
| `application.json` | Derived build-time metadata |
| `application.unchecked.elf` | Unvalidated intermediate link |
| `application.ld`, `application.map` | Preprocessed script and link map |
| `acceptance.su` | Compiler stack-usage report |

The JSON format `orgos-static-user-image-v1` records entry, page size,
actual region ends, capacity ends, immutable mapping ends, payload offsets
and file sizes, BSS bounds, private writable bounds, stack/guard bounds,
payload length and ELF/payload SHA-256 hashes. Addresses and sizes are JSON
integers. It contains no assumed physical addresses or kernel pointers.
It is a trusted build-time contract, not a user-supplied executable format.

`tools/user_image.py` checks ELF headers, input objects, dependency files,
sections, symbols, segments, entry, capacities, padding, offsets and bytes.
It rejects undefined symbols and remaining relocations. Payload bytes must
exactly match the concatenated ELF sections, and metadata must exactly
match the derived contract. Independent linking does not prove the absence
of literal privileged addresses in application instructions.

`make` and `make userspace` share one dependency graph. Grouped targets
publish the three validated artifacts once; another grouped rule generates
`application.embed.S` and `application.image.inc` using the same checker
and derived metadata. Compilation of the embedding object and descriptor
waits for validation. Kernel linking also requires a fresh validation check,
even when no inputs need rebuilding. An unchanged build neither recompiles
nor relinks the kernel.

Application source/header/link changes invalidate published artifacts and
generated embedding inputs before rebuilding. Packaging and validation
failures remove these inputs. A failed build must not be used to install an
older `kernel8.img` left from an earlier successful build. Separate concurrent
make processes writing the same output tree remain unsupported; `make -j4
all userspace` is supported within one dependency graph.

`make userspace-check` checks existing outputs without regenerating them and
removes them and embedding inputs on rejection. `make clean` removes all
application and embedding output. The standalone metadata format is
unchanged. No JSON or ELF is read at runtime.

## Embedded storage and ownership

`application_image.c` exposes one const descriptor generated from validated
metadata. It distinguishes logical content, rounded mappings, capacities,
payload offsets and high backing pointers. Checked conversions produce PAs;
application VAs are never cast to kernel pointers. Descriptor and physical
layout consistency are validated before user-root construction.

The current linked payload occupies PA `0xe7000..0xe9008`, with high alias
`0xffffff80000e7000`. The final eight bytes are the data template. Current
application mappings are below; ranges are half-open and every leaf is PXN.
The kernel high aliases of shared immutable storage are RO/XN; private
backing high aliases are RW/XN and denied to EL0.

| Context | User VA range | Physical range | EL0 | Owner |
| --- | --- | --- | --- | --- |
| Both | `0x800010000..0x800011000` | `0xe7000..0xe8000` | RO/X | Shared |
| Both | `0x800014000..0x800015000` | `0xe8000..0xe9000` | RO/XN | Shared |
| 0 | `0x800015000..0x800016000` | `0x1f2000..0x1f3000` | RW/XN | Private |
| 1 | `0x800015000..0x800016000` | `0x1f3000..0x1f4000` | RW/XN | Private |

Static backing is a bounded H2.9 choice. Both user roots use the same
immutable payload text/constants pages, one distinct private data/BSS page
per context and the existing separate stack pages. The five-page table
layout is unchanged: application leaves use the stack window's existing L3.
The idle TTBR0 root stays empty and TTBR1 remains privileged.

The payload has explicit linker boundaries inside `.rodata`, including the
retained initialised-data template. That template has no user mapping.
`.user_data` reserves two page-aligned NOLOAD pages after the private stacks.
The complete image reservation excludes them from page allocation. Their
high aliases are privileged RW/XN. Ordered physical-layout validation keeps
these pages separate from stacks, tables, other kernel objects and payload.

The sealed mapping superset does not isolate workloads within one root:
diagnostics can address the additional application mappings. The controlled
copy API remains stack-only for diagnostics. Applications also admit their
private writable capacity and actual constant content (read only); text
and constant padding remain rejected. The diagnostic-frame start
interface still accepts only the original
diagnostic page. A separate trusted image-aware start interface selects
the descriptor entry and initialises application memory.

## Initialisation and accounting

MMU initialisation zeros both new NOLOAD pages before sealing user roots.
Every successful existing context start scrubs its own stack and application
data page after admission checks. The separate serial `el0` path likewise
scrubs context 0's data before entering its root, and refuses to borrow an
owned context 0. Neither path clears the peer. Rejected starts preserve
retained evidence; reset alone need not clear backing.

Every successful context start scrubs **all privately backed user-accessible
memory, irrespective of workload type**. Application admission additionally
restores its initialised-data template. See the [admission
contract](application-admission.md) for validation and workload ownership.

The boot code/data totals count actual application instructions as code,
constants and retained template bytes as data, and both full private data
pages as data. Shared storage is counted once. The payload is subtracted
from aggregate rodata accounting before its actual content is added to the
appropriate categories; immutable page padding is reservation overhead.
The descriptor and kernel implementation overhead remain ordinary kernel
code/data. Existing internal section alignment retains its accounting rule.
The report separately prints application content, rounded immutable backing,
private data, existing stack capacity and descriptor size; these are subsets
or capacities, not additional terms to add to the aggregate totals.
NOLOAD backing does not appear in the raw file or runtime allocation count.

`kmap test` adds descriptor/AP/PXN/UXN checks, hardware read/write translation
probes at page boundaries, unmapped-region and alias checks, root restoration,
entry rejection and diagnostic/serial reuse checks. Its destructive backing
tests require both contexts EMPTY and reset only test-owned slots. After a
cold boot the pre-test backing report should show zero for both pages;
nonzero retained bytes after a later reset are permitted. These checks do
not execute the independent application or demonstrate instruction-fetch
permissions. See the [Pi
procedure](higher-half-testing.md#embedded-application-mappings).

The assembly entry is diagnostic only. After the C function returns, it
issues the existing NOP `svc #0` with zero arguments. The admission diagnostic
inspects the suspended workload and explicitly resets it without
resuming the following BRK. This supplies no normal application termination
convention, reusable C startup or wrapper library. The separate EXIT
diagnostic exercises normal application termination without replacing this
default entry behaviour.

The extended diagnostic mode resumes C across actual IPC_CALLs, consumes
replies and executes explicit protection negatives. Its separate derived
symbol metadata and completion convention are documented in
[execution acceptance](application-execution.md). The zero-mode entry
remains compatible with the default NOP diagnostics.
