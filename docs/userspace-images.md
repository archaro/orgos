# Embedded application catalogue

The kernel embeds a bounded immutable catalogue of independently linked
AArch64 ELF64 applications. Process capacity is normally four; catalogue
capacity remains two entries. There is no runtime loader, dynamic linking,
relocation or general application manager. See
[admission](application-admission.md), [startup](application-startup.md)
and [termination](application-termination.md).

## Selection and identity

`application_t` binds a trusted selector/name, its authoritative linked
payload bounds and its canonical `application_image_t`, including the
32-byte build-derived digest. Selectors are `APPLICATION_CONSOLE` (1) and
`APPLICATION_DIAGNOSTIC` (2). They are separate from immutable build
identity, exact process slot/instance identity and independently granted
resource authority. Catalogue membership grants no privileges.

Boot validates the complete catalogue before publishing availability.
Missing/duplicate/unknown selectors, name mismatches, malformed metadata,
overlap, incorrect packing/alignment and invalid per-image extents reject.
Enumeration and trusted lookup return canonical immutable entries. Mapping
and copy boundaries use constant-time canonical membership; they do not
hash payloads or scan unrelated images. Descriptor-copy validation checks
all supplied fields against the selected canonical image and its own
payload bounds. An equal digest cannot authorize substituted fields.

## Build interface

```sh
make -j4
make userspace-check
make -j4 CATALOG=diagnostic BOOT=none profile
make -j4 CATALOG=both BOOT=console profile
make -j4 CATALOG=both BOOT=none FIRMWARE=development \
  DIAG=multiprocess profile
```

`CATALOG=console|diagnostic|both` selects an allowlisted literal manifest
in `userspace/catalogues.mk`. `BOOT=console|none` independently selects
console automatic startup. Console boot requires console membership. The
default is `CATALOG=console BOOT=console FIRMWARE=production`, an
operational console. Diagnostic-only production is passive: it initializes
hardware without admitting a process. Including both images does not start
the diagnostic application. Either catalogue containing console can also
use `BOOT=none`.

`FIRMWARE=production|development` controls privileged executable fixtures.
Development `DIAG` selects a fixed trusted procedure. Console procedures
require console boot; other nonempty procedures require `BOOT=none`. These
are independent of ordinary diagnostic application membership.
[Development procedures](development-diagnostics.md) describe the choices.
The removed `APP=` interface is rejected, with no compatibility build path.

All selection strings and literal manifests are validated before path,
symbol, recipe or manifest-variable expansion. Each application manifest
explicitly defines its name, entry, private/shared/runtime sources and
approved compiler/linker options. Source authority comes from that
manifest, not the destination directory. An application cannot depend on
another application's private sources or headers, private kernel headers,
archives, unapproved libraries or exported kernel symbols.

Products live under `obj/FIRMWARE/CATALOG-BOOT/`. Kernel objects are in
`kernel/`; each image has independent `applications/NAME/` objects, staged
ABI headers, command stamps, checked ELF/payload/metadata and embedding.
Configuration records membership, ordering, boot policy, environment and
per-image manifests. Development procedure headers participate in kernel
dependency invalidation. Changing configuration requires no clean build.

## Fixed virtual layout

`src/el0_layout.h` is authoritative. The preprocessed application linker
script exports numeric assignments consumed by `tools/user_image.py`.

| Region | Capacity | User permission |
| --- | --- | --- |
| Text | 128 KiB | Read-only, executable |
| Constants | 32 KiB | Read-only, execute-never |
| Private data/BSS | 16 KiB per process | Read/write, execute-never |
| Stack | 4 KiB per process | Read/write, execute-never |
| Stack guard | 4 KiB | Unmapped |

| Region | Virtual interval, exclusive end |
| --- | --- |
| Stack guard | `0x7fffff000..0x800000000` |
| Stack | `0x800000000..0x800001000` |
| Unmapped separation | `0x800001000..0x800010000` |
| Text capacity | `0x800010000..0x800030000` |
| Constants capacity | `0x800030000..0x800038000` |
| Private writable | `0x800038000..0x80003c000` |

Every image uses these VAs. Same-image instances share immutable backing;
different-image instances map their respective text and constants. Each
runtime space owns four data pages, one stack page and five table pages.
The complete window fits the existing single L3 coverage range. Idle TTBR0
is empty; privileged aliases use TTBR1.

Only occupied rounded immutable pages are mapped. Unused whole pages,
inter-image padding, the other image's bytes and private initialization
templates are absent from user mappings. Controlled copies reject all text
and constant page padding. Writable capacity is cleared before copying the
selected image's logical data template; BSS, unused data and stack are
zero. The guard and page after writable capacity remain unmapped.

## Per-image validation and embedding

`tools/user_image.py` independently checks ELF64/AArch64 identity, the
entry, sections and LOAD permissions, canonical layout,
content/mapped/capacity bounds, compact payload, zero padding and absence
of dynamic/unresolved inputs. Packaging compares objcopy output with
independently constructed bytes. Each image's payload contains text,
constants and initialized data; it does not duplicate BSS or process
backing. Metadata remains `orgos-static-user-image-v2`.

| Product in `applications/NAME/` | Purpose |
| --- | --- |
| `application.build` | Validated application manifest |
| `application.ld`, `application.map` | Fixed layout and link map |
| `application.unchecked.elf` | Independent linker output |
| `application.elf`, `application.bin` | Checked ELF and compact payload |
| `application.json` | Layout, hashes and compilation provenance |
| `application.embed.S` | Namespaced read-only embedding |
| `application.image.inc` | Canonical descriptor initializer |
| `*.d`, `*.su`, `*.o.receipt.json` | Dependencies, frames and input receipts |

Each compile receipt binds object bytes, exact source/header contents and
its compiler command/tool identity. Validation checks the source/dependency
allowlist, staged public ABI equality and receipts against current inputs.
This catches stale objects even if an input's timestamp is preserved.
Per-image command stamps include compilation, assembly, preprocessing and
linkage. The image identity digests checked metadata, including payload/ELF
hashes and these input identities; it is build identity, not a capability.

`tools/application_catalogue.py` validates every selected member before
emitting the catalogue initializer and linker placements/assertions.
Symbols `__application_NAME_start/end` bound each payload independently.
`__application_storage_start/end` describe only aggregate read-only
storage, including inter-image alignment padding. They never select process
backing. Per-image capacity checks and the kernel's aggregate 16 MiB
physical bound are independent. Catalogue/descriptors occupy ordinary
read-only storage; all payload high aliases remain read-only and
execute-never.

Linker accounting sums actual code/constants/templates, accounts for
alignment and the complete kernel reservation, and retains the 16 KiB
kernel stack. Boot reports each image and aggregate storage/padding. `kmap`
image layout and region observations describe the calling process's image
and include its selector and copied digest. Historical execution evidence
retains the captured digest by value after destruction and reuse. A
comprehensive catalogue/process observation API remains deferred.

## Publication and verification

```sh
make userspace
make userspace-check
python3 tools/catalogue_build_test.py
python3 tools/application_runtime_test.py
python3 tools/image_boundary_test.py
```

`userspace-check` validates all selected existing products, including
required embedding files, without rebuilding to repair them. Invalid
products invalidate dependent generated artifacts. Every firmware build
also revalidates all selected images and existing generated embeddings,
including cached selections. Failure in either member blocks publication.
The final link gate compares each embedded object and payload, catalogue
selector/name and every descriptor field with checked metadata. It also
reconstructs raw firmware bytes from ELF load sections, including cached
products. Kernel ELF and raw image use temporary files followed by
replacement;
normal `make` atomically publishes validated selected bytes to top-level
`kernel8.img`. `profile` builds without publishing. `make clean` removes
all generated products. Concurrent publishers or builds of the same
selection are unsupported.

The native suites cover malformed singleton/multiple catalogues, selected
mapping/initialization/ownership, controlled copies, safe failures, reuse
and historical attribution. Isolated build tests exercise actual
compilation and publication under invalid selections, cross-application
dependencies, stale inputs/embedding, no-clean changes and aggregate
overflow. Six linked selection checks establish production fixture
exclusion and payload bounds. See [Pi
acceptance](application-catalogue-testing.md); native results do not
establish boot, barriers, USB/MIDI delivery or target latency.
