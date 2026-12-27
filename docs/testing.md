# Build and verification

Run GNU Make from the repository root with the AArch64 GNU toolchain.
`CROSS` overrides the default `aarch64-linux-gnu-` prefix. Python 3.9 or
later and GNU Make 4.3 or later support image generation and validation.

```sh
make -j4
make userspace-check
```

The default `CATALOG=console BOOT=console FIRMWARE=production` image starts
the protected console in slot 0 after trusted initialization. UART uses
115200/8N1, no flow control and local echo disabled. The diagnostic-only
catalogue with `BOOT=none` embeds the ordinary example without admitting
it.

## Selections and products

Build the six linked matrix selections, then run `userspace-check` with the
same arguments as each build:

```sh
make -j4 CATALOG=console BOOT=console FIRMWARE=production profile
make -j4 CATALOG=diagnostic BOOT=none FIRMWARE=production profile
make -j4 CATALOG=both BOOT=console FIRMWARE=production profile
make -j4 CATALOG=console BOOT=console FIRMWARE=development \
  DIAG=foreground-profile profile
make -j4 CATALOG=diagnostic BOOT=none FIRMWARE=development \
  DIAG=processes profile
make -j4 CATALOG=both BOOT=console FIRMWARE=development \
  DIAG=foreground-profile profile
```

Products are under `obj/FIRMWARE/CATALOG-BOOT/`. Kernel objects are in
`kernel/`; each independently linked image has its own `applications/NAME/`
objects, headers, commands, receipts, ELF, payload, metadata and embedding.
Configuration and effective commands/tool identities invalidate consumers
when membership, order, boot policy, environment or input content changes.
See the [catalogue contract](userspace-images.md).

`profile` builds without publishing. A normal build atomically publishes
its selected bytes to `kernel8.img`, including a cached selection:

```sh
make CATALOG=console BOOT=console FIRMWARE=production
cmp kernel8.img obj/production/console-console/kernel8.img
```

`userspace-check` validates existing products without repairing them. Run
it after the build finishes. It checks dependencies, ELF identity, entry,
LOAD permissions, capacities, mapped extents and padding. Kernel linker
assertions bound the complete physical reservation, including BSS, tables
and private backing, below the 16 MiB protected limit. See
[application images](userspace-images.md) and
[protected image layout](protected-image.md).

`make clean` removes generated products. Concurrent publishers and builds
of the same selection are unsupported. Distinct `profile` builds have
separate output directories and do not publish the shared image.

## Host checks

After building the six selections above, run relevant existing checks:

```sh
python3 tools/console_restart_test.py
python3 tools/application_runtime_test.py
python3 tools/fdt_test.py
python3 tools/kernel_ram_test.py
python3 tools/memory_information_test.py
python3 tools/system_information_test.py
python3 tools/policy_test.py
python3 tools/usb_midi_observation_test.py
python3 tools/usb_requests_test.py
python3 tools/midi_resources_test.py
python3 tools/midi_io_test.py
python3 tools/midi_work_test.py
python3 tools/development_test.py
python3 tools/catalogue_build_test.py
python3 tools/image_boundary_test.py
```

These execute production C mechanisms against modeled CPU, timer, UART,
MMIO and USB edges. They cover multi-page copies and scrubbing, descriptor
rejection, FDT/RAM bounds, grants, lifetime/cleanup gates, service codecs,
bounded application work, native MIDI queues/claims and completion owners.
The xHCI construction fixture exercises the shared internal-hub/downstream
device path with both context sizes, prepared topology checks, uncertain
command retry barriers and allocation/DMA-publication failure retention.
Endpoint fixtures exercise 300 real owner completions through Bulk IN,
Bulk OUT and hub-notification ring wrap, plus failed Link TRB publication
without producer advancement or automatic rearming.
The command fixture runs the actual controller dispatcher against modeled
MMIO, cache and provisioned DMA. It covers exact persistent references,
bounded pending polls, command/event-ring wrap, sticky failures and retained
late completions. The EP0 fixture covers copied setup/result lifetimes,
independent hub/peer operations, slot reuse, no-data/IN TD wrap and failure
retention. Neither asynchronous entry point dispatches or waits in these
models; hardware cache ordering and latency remain physical checks.
Image checks inspect actual link inputs, firmware selection, application
payload separation and privileged UART input ownership.

The console suite includes editor boundaries, input replacement and shared
dispatch. Memory and system suites call their own presentation handlers
directly. The policy suite includes USB automatic-policy client decoding;
the development suite includes foreground timing resets and accumulation.
The application runtime suite covers factory-backed process creation and
destruction, attachment/admission rollback, retained/quarantined release
failures, image packaging, mappings, controlled
copies, lifetime, watchdog and supervision. It also exercises exact
references, stale management requests, rejected-operation atomicity, blocked
cleanup and replacement-safe coordination.
It executes the actual `mmu_init()` boot path in production and development
modes with modeled architecture registers and CPU aliases. The fixture
checks registry initialization before structural validation/publication,
the 8 GiB RAM layout, idle-only registry and zero user preallocation at
one and two protected blocks. Malformed bootstrap tables,
idle roots and registries must reject before TTBR1 publication. Run this
fixture alone with `python3 tools/mmu_boot_test.py`.
Native-only inclusion of the real context owner tests instance exhaustion
without exposing a firmware counter setter or admission hook. The RAM suite
reuses its checked image fixture for physical mapping and allocator bounds.

The application runtime suite also links the production allocator-backed
factory, builder, exact mapping validator and stack probe. Native models
supply pointer/PA correspondence and hardware translation responses.
Negative cases substitute peer backing/tables, image associations, aliases,
physical extents, registrations, roots and mapping attributes. They check
rejected construction, admission and copies preserve storage and peer
state. A production-mode fixture verifies diagnostic executable mappings
remain excluded. The RAM suite corrupts every table word and checks a
synthetic linked reservation ending exactly at the kernel stack. The fixed
watchdog procedure also verifies retained lower-EL IRQ mappings through the
production observer after the application has terminated.

Native fixtures can also run under address/undefined-behavior sanitizers:

```sh
ASAN_OPTIONS=detect_leaks=0 \
UBSAN_OPTIONS=halt_on_error=1 \
CC='cc -fsanitize=address,undefined -fno-pie -no-pie' \
python3 tools/usb_midi_observation_test.py
```

The same `CC` override applies to the other native fixture scripts. It
instruments host fixtures, not the AArch64 kernel. ELF/source inspection
scripts do not execute native C fixtures.

## Target procedures and operation

`FIRMWARE=development DIAG=NAME` selects one fixed procedure per boot. The
[catalogue](development-diagnostics.md) defines parameters, EMPTY-slot,
idle-root, claim, terminal and exclusive hardware ownership requirements.
Production rejects diagnostic selections. Development `DIAG=none` runs no
procedure; `BOOT` independently controls automatic console startup.
`foreground-profile` starts the normal console and collects foreground
timing.

Use [console commands](console.md), [supervision](console-supervisor.md)
and [MIDI operation](midi-testing.md) for ordinary interaction. Neither
firmware has a privileged interpreter/editor. Copy the selected image to
the configured boot medium and inspect the native procedure outcome.
FINISHED means the procedure ended; REFUSED, UNAVAILABLE and INCONCLUSIVE
are not PASS.

A build or host fixture does not establish physical boot, AArch64 ordering,
interrupt delivery, DMA/cache integrity, retirement, external MIDI receipt
or target latency. Measure the relevant hardware path after changing it.
Local MIDI acceptance, USB completion and external observation are separate.
Timeout, cancellation or disconnect never establishes safe DMA reuse.

The [execution evidence schedule](execution-evidence-testing.md) lists
physical builds, exact console commands and automatic procedure outcomes
for capture, invalid PC/SP containment and retention across replacement.

The [space-factory schedule](user-space-factory-testing.md) covers
allocator-backed construction, runtime root registration, hardware probes,
TLB invalidation before release, PA reuse and static-console recovery.

The [process acceptance schedule](process-creation-testing.md) specifies
the automatic two-process procedure, console replacement, resource cleanup
and foreground profiling commands for allocator-backed normal execution.

The [catalogue schedule](application-catalogue-testing.md) specifies
mixed-image execution, the six-build matrix and exact console commands.

The [multiprocess schedule](process-capacity-testing.md) specifies the
full-capacity procedure, high-slot containment/reuse, matched console/MIDI
profiling and the classification of remaining independent fixed limits.
Native runtime coverage runs explicit capacities two, four and six.

The [structured observation schedule](process-observation.md) covers image
catalogues, exact process inspection and console recovery with occupied
slot zero. Its native fixtures also cover malformed codecs, replacement
between calls, failed admission and unpublished/retained quarantine.
