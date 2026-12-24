# Independent userspace images

`FIRMWARE=production|development` is independent of the ordinary application
selection. Production is the default and excludes privileged development
procedures even when `APP=diagnostic`. Development products use
`obj/development/APP/`; trusted `DIAG` selection is described in the
[procedure catalogue](development-diagnostics.md). Application source,
capacities and approved public dependencies are shared by both environments.

The kernel embeds one independently linked AArch64 ELF64 application.
The supported selections are `APP=diagnostic` (default) and `APP=console`,
configured by `userspace/applications/<APP>/application.mk`. Both use `_start`.
Each firmware embeds exactly one application; all products are isolated under
`obj/<APP>/`. The paths below illustrate the diagnostic selection.
The diagnostic selection supplies an ordinary C example; admission and execution are
explicit trusted operations rather than boot-time application startup.

## Build boundary

Application compilation admits OrgOS-owned fundamental/runtime headers, the
owned stdarg interface, shared formatter contract and staged
`syscall_abi.h`, `ipc_abi.h`, `console_abi.h`, `time_abi.h` and
`usb_abi.h`, `memory_abi.h` and `system_abi.h`. Kernel implementation
headers are not application dependencies. `-nostdinc` prevents accidental
host/compiler-header coupling. Application sources, common memory/formatter
support and syscall/IPC/console/time/USB/memory/system/MIDI wrappers compile
independently with the small code model, strict alignment and general-
register-only instructions.

No kernel object, kernel symbol export, archive search, dynamic linker,
libgcc or libc supplies application calls. Kernel and userspace memory
support are separate objects compiled for their respective environments.
The [runtime](application-runtime.md) describes the public C interfaces.

## Fixed layout

`src/el0_layout.h` is authoritative. The preprocessed application linker
script exports numeric layout assignments consumed by `tools/user_image.py`.

| Region | Capacity | User permission |
| --- | --- | --- |
| Text | 128 KiB | Read-only, executable |
| Constants | 32 KiB | Read-only, execute-never |
| Private data/BSS | 16 KiB per context | Read/write, execute-never |
| Stack | 4 KiB per context | Read/write, execute-never |
| Stack guard | 4 KiB | Unmapped |

Both contexts use the same user VAs and share immutable image backing.
Writable and stack pages have independent physical backing. Executable and
constant mappings cover only occupied rounded pages. Padding is not valid
instruction content or readable constant content for controlled copies.
The idle TTBR0 root is empty; the kernel and privileged aliases use TTBR1.

The complete static user window fits one existing 2 MiB L3 coverage range.
No additional table pages or contexts are required:

| Region | Virtual interval, exclusive end |
| --- | --- |
| Stack guard | `0x7fffff000..0x800000000` |
| Stack | `0x800000000..0x800001000` |
| Unmapped separation | `0x800001000..0x800010000` |
| Text capacity | `0x800010000..0x800030000` |
| Constants capacity | `0x800030000..0x800038000` |
| Private writable | `0x800038000..0x80003c000` |

Text/constants unused whole pages remain unmapped; their last occupied
page may contain zero padding. Controlled copies still reject every text
byte and constant padding. All four writable pages are mapped and admitted
for controlled copies, including BSS and unused bytes scrubbed at admission.
The page immediately after writable storage is unmapped. Kernel linker
assertions reserve two distinct contiguous 16 KiB NOLOAD writable extents
and two 4 KiB stacks inside the protected image reservation. They consume
physical backing; unused immutable virtual capacity does not.

## Validation and payload

`tools/user_image.py` checks the explicit input objects/dependencies, ELF64
AArch64 identity, entry symbol, section/segment layout, LOAD permissions,
alignment, capacities and unresolved/dynamic dependencies. Unsupported
sections and orphan linker input reject. Logical content bounds, mapped
extents and reserved capacities remain distinct.

The checked payload contains immutable text/constants and the initialized
data template. BSS and private pages are not duplicated into that payload.
Packaging compares GNU objcopy output with independently constructed bytes
and records the ELF/payload hashes. The generic metadata format is
`orgos-static-user-image-v2`.

| Product under `obj/diagnostic/userspace/` | Purpose |
| --- | --- |
| `application.ld` | Preprocessed fixed layout |
| `application.unchecked.elf` | Independent linker output |
| `application.elf` | Validated ELF |
| `application.bin` | Checked embedding payload |
| `application.json` | Derived layout, extents and hashes |
| `application.embed.S` | Generated immutable payload embedding |
| `application.image.inc` | Kernel descriptor initializer |
| `application.map` | Linker map |
| `*.d`, `*.su` | Dependencies and compiler stack usage |

`make userspace-check` checks current products without rebuilding them.
Invalid products invalidate their dependent embedding artifacts. Packaging
and embedding share one publication path; generated data does not depend
on private application symbols or test protocols.

## Admission and storage ownership

The kernel validates `application_image` before constructing or admitting
an application context. [Admission](application-admission.md) initializes
private pages and registers through the context owner. The initialized data
template is copied only to its logical extent; BSS and unused private bytes
are zeroed. Reset removes the association; the next admission scrubs backing.

Linker memory accounting counts actual application code/constants/template
once, shared immutable mapping extents separately from capacities, and
static per-context writable/stack backing in the kernel reservation.
Boot memory reporting and `kmap` expose current bounds. Capacity is not a
claim that every page is occupied.

## Build and publication

```sh
make
make userspace
make userspace-check
```

Objects and generated products are isolated under `obj/diagnostic/`.
Content-tracked compiler/linker commands rebuild consumers when flags or
tools change. The kernel links the checked payload and atomically publishes
`obj/diagnostic/kernel8.img` as `kernel8.img`. An invalid build does not
publish a replacement. `make clean` removes generated products.

There is no runtime ELF parsing, dynamic loading, relocation or general
application manager. [Startup](application-startup.md) and
[termination](application-termination.md) define ordinary C lifetime.

The console compiles separate function/data sections and discards
unreferenced sections at its static application link. Entry and immutable
backing sections remain explicitly retained by the application linker.
Reusable runtime APIs remain implemented for other applications; an unused
routine need not occupy this console image. Image/dependency validation,
permissions, capacities and controlled-copy padding rules still apply to
the resulting ELF and embedded payload.
