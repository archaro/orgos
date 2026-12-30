# Embedded application images

The kernel embeds an immutable catalogue of independently linked AArch64
ELF64 applications. The catalogue holds console and diagnostic images;
configured process capacity is independent and normally four.

```sh
make -j4
make -j4 DIAG=staged
make -j4 CATALOG=both BOOT=console
```

`CATALOG=console|diagnostic|both` selects literal manifests in
`userspace/catalogues.mk`. `BOOT=console|none` independently controls
console admission. Console boot requires console membership. Linking an
image does not execute it or grant authority. A diagnostic-only production
boot initializes hardware without starting an application or interpreter.

Ordinary application creation admits a live STAGED process. Trusted policy
prepares grants/resources and explicitly launches it to READY before dispatch.
This also applies to the ordinary diagnostic C image and development
application fixtures; dedicated architectural DIAGNOSTIC workloads have a
separate trusted READY-on-creation contract.

`DIAG=name` selects one privileged development procedure and defaults its
catalogue/boot choices appropriately. With no diagnostic the build is
production and excludes privileged fixtures; `FIRMWARE` is no longer a user
setting. Products live under `obj/production|development/CATALOG-BOOT/`;
each image has private objects, staged headers, commands, receipts, ELF,
payload and embedding metadata. `make image` builds/checks without publishing;
normal `make` validates and atomically publishes `kernel8.img`. Concurrent
builds of the same selection/publisher are unsupported.

## Image contract

Each canonical `application_t` binds selector/name, payload bounds and
`application_image_t`, including a 32-byte build identity. This identity
is separate from process identity and resource authority. Boot validates
catalogue membership, ordering, packing, occupied extents, permissions,
padding and canonical metadata before publishing availability.

Applications use fixed virtual capacities from `src/el0_layout.h`: 128 KiB
text, 32 KiB constants, 16 KiB writable data/BSS and a 4 KiB guarded stack.
Occupied rounded mappings differ from capacity. Text is RX; constants are
RO/XN; private writable storage and stack are RW/XN. Unoccupied capacity
and guards are unmapped. Instances of the same image share immutable
physical backing; different images may use identical VAs with distinct
immutable backing. Every instance has independent writable/table storage.

Application manifests define permitted sources, headers, entry and options.
They cannot import another application's private sources or kernel-private
headers. Generated dependencies and content/command receipts invalidate
stale products. `make check` revalidates the selected complete image without
rebuilding it; normal builds already perform that audit before publication.
The kernel's ELF assertions bound the complete linked physical reservation.

There is no dynamic loader, relocation or runtime catalogue modification.
Add/edit applications through the manifests and update consumers directly.
See [runtime](application-runtime.md), [processes](el0-contexts.md),
[package checker](../tools/user_image.py) and
[catalogue checker](../tools/application_catalogue.py).
