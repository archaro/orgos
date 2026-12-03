# Independent userspace application images

`make userspace` builds a separately compiled and linked freestanding GNU17
diagnostic application. It produces a checked ELF, compact payload and
derived JSON metadata in `obj/userspace/`. The default `make` still builds
only the kernel. The application is not embedded, mapped, admitted or
executed by the kernel.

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
only a staged copy of the approved `src/syscall_abi.h`. It does not use
`-Isrc`. Local application headers remain available. The checker rejects
dependency files naming files in `src/`; the staged ABI header is the
explicit exception to the source boundary. The layout header is consumed
separately by linker-script preprocessing, not application compilation.

The checker uses Python 3.9 or later and its standard library, with GNU
objcopy for payload generation. Python is required only by the explicit
userspace targets and their host tests, not the default kernel build.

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

These application capacities do not install mappings or enlarge the
existing private stack. Stack-usage reports are compiler frame estimates,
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

Future embedding must align the payload's base to 4 KiB and preserve
exclusive ownership of every mapped immutable page, including final-page
padding. No executable or constant backing page may contain unrelated
kernel objects or data-template bytes. The current payload already
separates these regions by complete pages; the future kernel link must
enforce physical base alignment and protection as well.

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

`make userspace` invalidates all three published artifacts before invoking
the incremental object/link build, including when a prerequisite is missing
or compilation fails. Packaging uses temporary files, then publishes the
checked set. A validation/publication failure removes the published set.
Consumers must wait for successful completion of the target; separate
concurrent build processes writing the same output tree are unsupported.
`make userspace-check` rechecks existing outputs without regenerating them
and removes them on rejection. `make clean` removes the entire output tree.

## Execution constraints for subsequent work

Static backing is a bounded H2.9 choice. The accepted mapping plan keeps
the existing five-page user-root topology and seals a fixed superset of
diagnostic and application mappings. This does not isolate workloads
within a root: diagnostic code can also address application mappings.
Different contexts must still have distinct private writable backing.
Image-specific controlled-copy and legacy-SVC admission remain required.
None of these new mappings or admission rules is implemented yet.

For H2.9.1d, every successful context start must scrub **all privately
backed user-accessible memory, irrespective of workload type**. Application
admission must then restore its initialised-data template. This includes
the future private data page when starting a diagnostic workload, because
the sealed mapping superset still exposes that page. Current admission
continues to clear only the existing stack page.

The assembly entry is diagnostic only. After the C function returns, it
issues the existing NOP `svc #0` with zero arguments. A future verifier
must inspect the suspended workload and explicitly reset it without
resuming the following BRK. This supplies no normal application termination
convention, reusable C startup, wrapper library or new syscall. Runtime
and lifecycle support belong to H2.9.2.
