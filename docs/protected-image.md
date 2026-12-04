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
unchanged.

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

Fifty reserved pages occupy 204800 bytes. This is 57344 bytes more table
backing than the earlier one-block architecture. Bootstrap pages count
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
relocation and reservation handling remain unchanged. Firmware loading may
already have destroyed overlapping bytes; this guard prevents subsequent
clearing and cannot recover previously overwritten data.

## User mappings and fault expectations

Each user root retains exactly five pages. The diagnostic executable keeps
VA = PA, but its code L3 attaches at the L2 index containing that page.
Its leaf index is relative to that block. Only the intended diagnostic page
is mapped there. Application virtual addresses and immutable/private
mappings, empty idle TTBR0, controlled copies, syscalls, IPC and EXIT are
unchanged.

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

## Build and native verification

From the repository root:

```sh
make clean
make -j4 all userspace
make userspace-check
python3 -B tests/kernel_map_test.py
python3 -B tests/boot_guard_test.py
python3 -B tests/capacity_build_test.py
python3 -B tests/context_admission_test.py
python3 -B tests/user_memory_test.py
python3 -B tests/application_exit_test.py
python3 -B tests/application_execution_test.py
python3 -B tests/user_image_test.py
python3 -B tests/embedded_image_test.py
```

Mapping tests exercise production descriptor construction, exact validation,
address checks and allocator code under simulated RAM. They cover boundary
counts, maximum/over-limit, wrong registration/backing/links/leaves,
permissions, inactive references, holes, alignment, both diagnostic code
positions, image exclusion and final-block free pages. They do not execute
AArch64 or access physical RAM.

The FDT test is an equivalent arithmetic model plus linked instruction
ordering/byte-order inspection. It is not execution of the assembly guard.
Build fixtures alter capacity and invalid layouts only in disposable trees;
negative links must publish no replacement firmware. A previous image can
remain on disk after a failed build and must not be treated as its result.

## Isolated cross-boundary images

```sh
python3 -B tests/capacity_fixtures.py --output /tmp/orgos-capacity-fixtures
cat /tmp/orgos-capacity-fixtures/manifest.json
```

The generator copies sources into disposable trees. It records source
fingerprint, baseline, compiler, configurations, exact symbols, section
sizes and image SHA-256 identities. It preserves separately named ELF and
firmware files; it never replaces normal `kernel8.img`.

| Image | Disposable configuration | Coverage |
| --- | --- | --- |
| Normal `kernel8.img` | Unmodified Makefile | Private backing/high stack above 2 MiB |
| `kernel8-capacity-immutable.img` | Referenced 0x240000-byte constants | Immutable span and payload beyond 2 MiB |
| `kernel8-capacity-executable.img` | 0x220000-byte text prefix, 4096 constants | Called code, high transition and diagnostic page beyond 2 MiB |

Both generated images activate at least three protected L3s. The executable
fixture places real `kernel_entry`, main and fixture functions after its
prefix; unused padding alone is not its execution evidence. Both fixtures
read marker constants before permanent-map installation and again later,
check initialized/zero storage, and print an observed executed PC. They
probe denied high write translations for constant endpoints without an
unsafe attempted EL1 write.

Each fixture also claims a free page between actual image end and protected
end through `page_claim_run()`. It checks reservations, normal RW/XN mapping,
hardware write translation, actual writes/reads, release and accounting.
Failure to obtain a suitable page is FAIL, not skipped PASS.

## Raspberry Pi acceptance

Hardware acceptance and masked-audit timings require developer execution.
For each of the three images, record its hash, configuration and manifest
placements. Install that selected image as firmware `kernel8.img`, leaving
DTB/configuration unchanged, and cold boot. Require normal mailbox/FDT/USB
startup and `Console ready.`. The two fixtures must print:

```
Capacity fixture tail PA=...: PASS
Capacity fixture: PASS ...
```

Check their observed PC and constant PAs against their ELF/manifest. For
executable placement, PC must be beyond the old physical boundary after
subtracting the established high VA base. The normal image has no fixture
markers. Require boot/kmap capacity, protected end and registered counts to
match that image, rather than historical addresses.

Run for every image:

```text
physmem
page
usb devices
usb resources
el0ctx status
kmap
kmap test
svc
el0
el0ctx application test 0
el0ctx application test 1
el0ctx application execution
el0ctx application termination
usermem test
syscall test
ipc test
ipc integration
el0ctx status
kmap
```

Require every mandatory aggregate PASS with zero failures; both slots must
be EMPTY after cleanup. Application mapping/admission/execution/termination
retain their existing coverage. IPC integration retains six scenario PASS
markers, `31/31 verified` normal clients and `328/328 steps`. For relocated
code, the established serial, legacy, syscall and IPC clients must actually
execute; an unrelated fetch probe is insufficient.

Run the copyable normal/fault/cross/alias sequence for both IDs in
[normal application termination](higher-half-testing.md#normal-application-termination).
Normal legacy contexts must finish 42 after five yields. Negative cases
must show the exact layout-derived translation syndrome and protection
PASS, retained raw fault, peer preservation and required reset. Complete
the surviving-peer variants in the established independent-context tests.
Clean up only your own instances with `el0ctx reset 0` / `el0ctx reset 1`.

Measure exact masked audits on the normal image and a three-L3 fixture:

```text
kmap audit start
kmap
kmap test
el0ctx application execution
el0ctx application termination
usermem test
syscall test
ipc test
ipc integration
kmap audit stop
kmap audit status
uptime
usb resources
page
```

Record calls, failures, total/mean/max masked microseconds and observed
foreground responsiveness. No earlier timing measurement is available in
the repository for a numerical comparison. Do not weaken exact checks to
meet a timing target.

With asynchronous UART or supported USB-MIDI input:

```text
irq arm
el0ctx application execution
irq
```

Only valid observed samples establish IRQ coverage. Check high vectors,
handler/stack, roots and actual application PC; NOT OBSERVED stays
unobserved. Keep the existing sustained-service and repeated cold-boot
checks. Compare USB/page counts only in equivalent device states.

Use the established bidirectional raw-MIDI procedure with observed bindings:
require Pi-to-peer `BF 66 2A F0 7D 66 2A F7`, then peer-to-Pi
`BF 66 2B F0 7D 66 2B F7`, with ordered CC/SysEx input and no loss. Use an
independent peer and separate startup traffic. Queue acceptance is not
physical-delivery evidence.

Record build/static, native simulation, full structural validation,
hardware translations, executed accesses/faults, observed IRQs and physical
MIDI separately. Restore the normal unpadded firmware as the intended final
artifact. Package closure requires successful developer Pi acceptance.
