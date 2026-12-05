# Independent userspace application images

`make userspace` builds a separately compiled and linked freestanding GNU17
diagnostic application. It produces a checked ELF, compact payload and
derived JSON metadata in `obj/acceptance/userspace/`. The normal kernel
build embeds
that checked payload and constructs its mappings in both sealed user roots.
Trusted [image-aware admission](application-admission.md) can execute it
through a default NOP suspension or the private
[execution acceptance protocol](application-execution.md).
[Freestanding types and memory support][support-interface] and
[syscall/IPC and termination wrappers][runtime-interface] are available.
[Reusable startup](application-startup.md) supports int main(void) in the
runtime_test selection. Normal [termination](application-termination.md)
also retains its private acceptance diagnostic mode.

## Build boundary

`userspace/applications/acceptance/entry.S` calls the C workload in
`userspace/applications/acceptance/acceptance.c`; its private protocol header
lives beside these sources. Shared linker and image-layout inputs remain
at the userspace root.
The workload retains a non-inlined call, volatile automatic variables,
constant reads, initialised writable storage and BSS reads/writes.

Application objects and dependency files are separate from kernel objects.
The compiler uses Cortex-A72, GNU17, `-O2`, freestanding compilation,
no builtins, stack protector, PIC or PIE, general registers only, strict
alignment and the small code model. Unwind-table generation is disabled.
`-fstack-usage` retains C frame reports alongside their application objects
under `obj/acceptance/userspace/applications/acceptance/`.

The link passes the explicit workload, layout, memory and runtime objects
listed by the selected application to GNU ld.
There are no implicit startup objects, standard libraries, libgcc, kernel
objects or kernel symbol exports. Compiler-generated support references
must resolve within those objects or fail the independent link. The
acceptance wrapper mode uses the memory helpers within that independent
application namespace.

Application compilation retains `-nostdinc`, with explicit paths to the
OrgOS-owned `userspace/include/` headers and staged approved
`src/syscall_abi.h`/`src/ipc_abi.h` copies. Local application headers remain
available. It never adds `-Isrc` or system include directories. The checker
validates the complete observed dependency closure, including the explicit
common memory source, and rejects kernel-private or external headers.
The layout header is consumed only by linker-script preprocessing.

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

The ELF is a little-endian AArch64 ET_EXEC. The selected trusted
application configuration supplies `USER_ENTRY := acceptance_entry` and
`USER_DIAGNOSTICS := acceptance` for the normal build. The preprocessed
linker script selects that entry; the checker independently requires the
ELF entry to match the selected symbol and lie in actual executable content.
Runtime_test selects `_start` and `runtime_test` diagnostics, with generic
image metadata and no acceptance symbols. Disposable fixtures use their own
entry and `none` diagnostics. This is not
a public entry override or runtime entry mechanism.
Its three LOAD segments contain RX text, R constants and RW data/BSS.
Load addresses are compact payload offsets beginning at zero, not CPU
physical backing addresses. Runtime VMAs remain fixed independently of
the kernel's eventual physical placement.

`__app_text_start/end` and `__app_rodata_start/end` delimit logical content.
Their output sections extend to complete 4 KiB pages using zero padding.
Executable content is mandatory. Logical constants may be empty: start
then equals end, but the mapped extent is exactly one zero-filled page.
For nonempty constants the extent is the usual page round-up. The zero-byte
PROGBITS input in `image_layout.S` establishes the output section type even
when the workload contributes no constants; it adds no logical bytes.
Advancing GNU ld's location counter alone would produce NOBITS. The checker
requires real PROGBITS bytes, RO section flags and the exact R LOAD extent.
This minimum page is a limitation of the present static representation,
not a requirement for every future executable format.
The mapping extent is that rounded output section, while the capacity can
be larger. Entry must lie in actual text, not its final-page padding.
Both immutable sections and their payload offsets are page aligned.

The payload concatenates padded text, padded constants and exactly the
initialised-data bytes. Data/BSS share one permitted private writable
region. Initialized data and logical BSS may each be empty independently.
`.data` is absent or empty only when its authoritative logical size is zero.
The RW LOAD has that exact file size and a full private-page memory size.
With absent data, GNU ld emits a page-sized file offset but the compact LMA
still equals the payload end. BSS is NOBITS and contributes no payload bytes.
`__app_bss_start/end` delimit logical BSS; `.bss` extends from its logical
start to the private capacity end as deterministic reservation padding.
That padding is not logical BSS. A fully occupied data region may leave no
BSS section or reservation. The checker verifies these exact
representations. Alignment gaps before BSS belong to the private region
and must be cleared at admission.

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

| Path below `obj/acceptance/userspace/` | Meaning |
| --- | --- |
| `application.elf` | Validated independent ELF for inspection |
| `application.bin` | Validated compact payload |
| `application.json` | Derived build-time metadata |
| `application.unchecked.elf` | Unvalidated intermediate link |
| `application.ld`, `application.map` | Preprocessed script and link map |
| `acceptance.su` | Compiler stack-usage report |

The JSON format `orgos-static-user-image-v2` records entry, page size,
the trusted entry symbol, actual region ends, capacity ends, immutable
mapping ends, payload offsets
and file sizes, BSS bounds, private writable bounds, stack/guard bounds,
payload length and ELF/payload SHA-256 hashes. Addresses and sizes are JSON
integers. It contains no assumed physical addresses or kernel pointers.
It is a trusted build-time contract, not a user-supplied executable format.
It contains no acceptance symbol dictionary. An explicitly selected
acceptance build separately publishes `application.acceptance.json`
(`orgos-acceptance-diagnostics-v1`), pinned to the ELF hash, and generates
`application.acceptance.h`. Required symbol type, section, size, alignment
and logical containment checks remain mandatory for this contract. A generic
build generates neither file and rejects stale acceptance products.
Coincidental symbol names cannot enable diagnostics.

`tools/user_image.py` checks ELF headers, input objects, dependency files,
sections, symbols, segments, entry, capacities, padding, offsets and bytes.
It rejects undefined symbols and remaining relocations. Payload bytes must
exactly match the concatenated ELF sections, and metadata must exactly
match the derived contract. Independent linking does not prove the absence
of literal privileged addresses in application instructions.

`make` and `make userspace` share one dependency graph. Grouped targets
publish the validated artifacts once; another grouped rule generates
`application.embed.S` and `application.image.inc` using the same checker
and derived metadata, plus the acceptance header only when selected.
`application.build` tracks trusted entry and diagnostic selection with a
content-stable prerequisite for linkage and diagnostic consumers. It records
the selected name, entry, diagnostic contract and explicit input list.
`application.identity.h` supplies the trusted boot name independently of the
image descriptor.
Compilation of the embedding object and descriptor waits for validation.
Kernel linking also requires a fresh validation check,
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
application and embedding output. Older metadata schemas fail validation.
No JSON or ELF is read at runtime.

## Embedded storage and ownership

`application_image.c` exposes one const descriptor generated from validated
metadata. It distinguishes logical content, rounded mappings, capacities,
payload offsets and high backing pointers. Checked conversions produce PAs;
application VAs are never cast to kernel pointers. Descriptor and physical
layout consistency are validated before user-root construction.

Physical payload and private backing addresses follow the actual kernel
link; inspect `obj/acceptance/kernel8.elf` and boot memory reporting for
this build.
Both contexts share the mapped text and constants extents from the generated
descriptor. Their complete private data pages remain distinct RW/XN backing.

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
restores its initialised-data template only when nonempty. For a zero-size
template the pointer is a payload-end marker; it denotes no accessible byte.
No template extent conversion, copy, comparison or physical alias probe is
performed in that case. Complete private-page scrubbing still occurs. See
the [admission contract](application-admission.md) for validation and
workload ownership.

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
convention for acceptance. Ordinary C applications select reusable startup
separately. The reusable wrapper bridge
does not replace this raw acceptance entry. The separate EXIT
diagnostic exercises normal application termination without replacing this
default entry behaviour.

The extended diagnostic mode resumes C across actual IPC_CALLs, consumes
replies and executes explicit protection negatives. Its separate derived
symbol metadata and completion convention are documented in
[execution acceptance](application-execution.md). The zero-mode entry
remains compatible with the default NOP diagnostics.

## Diagnostic availability

`APPLICATION_ACCEPTANCE_DIAGNOSTICS` is an explicit 0/1 kernel build input,
derived from the trusted selection and checked by
`application_diagnostics.h`. Generic descriptor, mapping, admission and
READY-state copy tests do not execute ordinary application instructions.
They retain full private-page capacity and diagnostic-workload stack-only
policy checks. Empty constants admit no controlled-copy bytes anywhere in
their mapped backing; text and immutable padding remain rejected.

Known NOP claims, sentinel BRK, calculation/control/result structures,
application IPC, exact protection sites and termination modes belong to the
acceptance contract. The normal build retains all those assertions.
Without that contract, execution/termination commands report UNAVAILABLE;
admission, user-memory and IPC aggregates label their generic coverage and
explicitly report unavailable workload cases. Diagnostic IPC integration
remains independently available. See the [focused validation
procedure](higher-half-testing.md#generic-image-validation-regression).

`tests/generic_image_test.py` checks all eight logical constants/data/BSS
combinations in temporary trees, including a minimal own-entry image with
all three empty. It checks generic kernel linkage, generated descriptors,
real section/LOAD shapes, malformed inputs and diagnostic publication.
Native checks use the production descriptor validator, admission and copies
with simulated backing/root operations; they execute no AArch64 workload.

| Property | Generic requirement | Acceptance contract |
| --- | --- | --- |
| Entry | Trusted symbol in actual text | Known entry/instruction sites |
| Constants | Empty allowed; owned RO/XN page | Required object/known bytes |
| Data/BSS | Optional; full private capacity | Initial/zero/control objects |
| Admission | READY/frame/scrub/template | First NOP/claims/completion |
| Execution | No workload result assumed | Calculation/two-instance order |
| IPC | Diagnostic clients/transport policy | NOP claims/app requests/replies |
| Protection | Permissions/guards/aliases/roots | Exact fault sites/sentinel |
| Termination | Existing mechanism/lifecycle | Modes/statuses/known results |

The image checker and embedding own generic entry/region metadata;
`application_acceptance_diag.c` owns acceptance control, calculation,
execution/protection and termination assertions. `console_user_memory.c`
keeps READY/capacity tests generic and gates its NOP/sentinel lifecycle
cases. `console_ipc.c` gates application NOP claims and buffer cases while
retaining independent diagnostic clients. `application_diag.c` uses mapped
extents and skips empty-template physical probes. `el0_context.c` already
skips zero-size template conversion/copy; `user_memory.c` already bounds
constant reads by logical content. Neither mechanism needs acceptance
symbols. `kernel_map.c` and `mmu.c` use immutable mapped extents, never
logical nonemptiness or calculation behaviour, and retain their topology.

## Build-time application selection

The public selector is `APP`. The permanent supported applications are
acceptance (the default) and runtime_test:

```sh
make
make APP=acceptance
make -j4 APP=acceptance all userspace
make APP=acceptance userspace-check
make APP=runtime_test
make APP=runtime_test userspace-check
```

Default and explicit acceptance builds use the same outputs. Unknown names,
empty values, multiple words, paths, unsupported punctuation and Make
expressions reject against the exact allowlist before deriving paths or
recipes. This validates selection, not arbitrary Makefile overrides.
There is no separate public PROFILE, source-list, entry or diagnostic knob.

`userspace/applications/acceptance/application.mk` is trusted build source.
It explicitly lists the name, sources, entry, diagnostic contract, shared
image objects and explicit common-memory/runtime wrapper sources. Entry
and diagnostic settings retain their established meanings. The build
performs no dynamic discovery. Adding an application requires a reviewed
allowlist/configuration change. Runtime_test selects _start, ordinary main.c and the trusted
runtime_test diagnostic contract, without acceptance metadata. Its explicit
support list includes reusable start.S and wrappers. No console application
is implemented.

Every selected build has this structure:

```text
obj/<application>/
  kernel/                 C/assembly objects, dependencies, embedding object
  userspace/
    applications/<name>/  application objects, dependencies, stack reports
    include/              staged ABI headers
    image_layout.S.o      shared image input, separately compiled
    common/memory.o       independent memory support and dependency/stack files
    application.build     stable configuration observation
    application.identity.h
    application.ld        preprocessed linker script
    application.map
    application.unchecked.elf
    application.elf
    application.bin
    application.json
    application.embed.S
    application.image.inc
    application.acceptance.json  acceptance contract only
    application.acceptance.h     acceptance contract only
  kernel.ld
  kernel8.elf
  kernel8.img
kernel8.img                selected top-level publication
```

Kernel objects are separately compiled per application, including diagnostic
consumers. No profile consumes another profile's generated headers or
metadata. The image tool receives explicit userspace and kernel directories,
requires sibling `userspace/` and `kernel/` directories within the same build,
and rejects mismatches before mutation. Validation failures invalidate only
that application's embedding inputs and dependent kernel objects. Generic
metadata remains version 2 and the execution descriptor is unchanged.

A normal build first validates and produces its profile-specific firmware.
`tools/publish_image.py` then compares its bytes with top-level `kernel8.img`.
Equal bytes leave the destination and timestamp unchanged. Different bytes
are written to a temporary sibling file and atomically replace the old file.
This runs even when a cached selection is older than the current top-level
image. Unchanged selections do not recompile or relink cached products.

A failed build or validation stops before publication. A failed atomic
replacement preserves the previous destination. Last successful profile and
top-level images may remain on disk; an error does not identify either as
a successful product of the current invocation. Do not install retained
firmware as the result of a failed build.

Ordinary `make -j4` and `make -j4 all userspace` have one writer for each
grouped publication target. `make APP=acceptance profile` builds and checks
only the profile-specific firmware, without publishing the top-level file.
Separate different-application builds may run concurrently using `profile`
and isolated output paths. Concurrent builds of the same application and
simultaneous top-level publishers are unsupported. There is no build-locking
framework. Only one application is embedded in any resulting firmware.

`make userspace` builds and checks the selected independent image.
`make userspace-check` validates existing products without regenerating
missing or invalid artifacts. Ordinary builds regenerate missing required
metadata, embedding sources, identity headers and objects. Configuration
observations are compared before replacement so unchanged files do not
force recompilation. `make clean` removes all application build trees,
obsolete flat `obj/` outputs and top-level firmware; source trees remain.

Boot memory reporting prints `Embedded application: acceptance` from trusted
build configuration. It does not interpret application data or expand the
generic execution descriptor. Confirm this field after installing firmware.

`tests/application_selection_test.py` adds a second own-entry generic
application only within a disposable source tree. It exercises malformed
selections, cached switching, private/shared dependencies, failure retention,
missing products, concurrent profile builds and atomic replacement failure.
It creates no permanent application or extra Pi installation requirement.
The existing generic-image test independently retains the complete eight-case
empty-region matrix through the selected build paths.

[support-interface]: freestanding-support.md

[runtime-interface]: application-runtime.md

Effective compiler, assembler, preprocessor, linker and objcopy commands
are content-tracked under `obj/<application>/commands/`. Tool identity
includes the resolved executable, its timestamp/size and version. Objects
and links depend on their command records, so flag/tool changes rebuild
actual consumers without cleaning. Unchanged command records retain their
timestamps and inactive application selections remain untouched.
