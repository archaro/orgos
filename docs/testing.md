# Building and running OrgOS

Run GNU Make from the repository root. The AArch64 toolchain prefix is
`aarch64-linux-gnu-`; override `CROSS` for another installation. Python 3.9
or later and GNU Make 4.3 or later are required for image validation and
artifact generation.

```sh
make -j4
make userspace-check
```

The default embedded application is `diagnostic`, an ordinary C example using
NOP, caller identification, echo IPC and normal EXIT. It is linked
independently from the kernel and does not start automatically at boot.
`APP=diagnostic` selects it explicitly. `APP=console` selects the initial
interactive EL0 client; all other application names reject. Validate both:

```sh
make APP=diagnostic
make APP=diagnostic userspace-check
make APP=console
make APP=console userspace-check
```

Paths below use `diagnostic`; console products use `obj/console/` instead.
Switching back to a cached selection republishes the selected bytes, even if
that image is older. Each selection embeds exactly one independent application.

## Build products

Kernel objects and firmware live in `obj/diagnostic/kernel/` and
`obj/diagnostic/kernel8.img`. Application objects, ELF, payload and layout
metadata live in `obj/diagnostic/userspace/`. The selected firmware is
compared and atomically published to `kernel8.img`.

`make userspace` builds and validates the independent application.
`make userspace-check` checks existing products without repairing missing
or invalid files. The checker enforces LOAD permissions, fixed capacities,
entry placement, dependency boundaries and explicit object inputs. It
rejects unresolved/dynamic dependencies and unapproved headers or sources.
Compiler warnings, C layout assertions and linker bounds remain enabled.

Effective commands and tool identities are tracked under
`obj/diagnostic/commands/`. Changed commands rebuild their consumers;
identical command records preserve timestamps. Dependency files track
headers. `make profile` builds the selected firmware without publishing
`kernel8.img`. Concurrent builds of the same selection or concurrent
publishers are unsupported.

`make clean` removes generated objects and firmware. It does not alter
sources or boot configuration. Failed builds do not publish replacement
firmware. Build and image checks do not establish physical device behavior.

## Raspberry Pi operation

Copy `kernel8.img` to the Pi boot partition and cold boot. Require normal
higher-half kernel and USB startup, `Embedded application: diagnostic` and
`Console ready.`. Use 115200 baud, eight data bits, no parity, one stop bit
and no flow control on the UART terminal.

The [console reference](console.md) describes diagnostic commands and their
ownership requirements. Useful initial observations are:

```text
kmap
irq
terminal status
el0ctx status
usb devices
usb resources
```

`svc`, `el0`, `kmap test`, `usermem test`, `syscall test`,
`ipc test` and `ipc integration` inspect execution, mappings and ABI behavior
on the target. Respect each command's EMPTY-slot requirement and preserve
unrelated retained evidence. USB/MIDI synthetic self-tests are described in
[the MIDI diagnostic guide](midi-testing.md); physical MIDI delivery needs
an external peer.

In diagnostic firmware, inspect the ordinary application one bounded entry at a time:

```text
el0ctx application start 0
el0ctx resume 0
el0ctx resume 0
el0ctx resume 0
el0ctx resume 0
el0ctx status 0
```

The four entries perform NOP, GET_CONTEXT_ID, echo IPC and EXIT. Expect
EXITED with application status 0. Inspect the retained state before
`el0ctx reset 0`. A fault requires explicit reset before another admission.
Each resume returns to the ordinary foreground loop; there is no scheduler
or preemption of application code that never traps.

## Initial EL0 console on Pi

Build/publish `make APP=console`, copy `kernel8.img` to the Pi and boot.
Require `Embedded application: console`, normal USB startup and ordinary EL1
operation. Disable host terminal local echo. Run:

```text
terminal status
el0ctx status
terminal console 0
```

Require KERNEL initially and an EMPTY selected slot. After bounded handover,
require the application banner (`OrgOS EL0 console`) and its `OrgOS> ` prompt.
Type printable characters and Enter: require echo and no EL1 command dispatch
(e.g. typing `uptime` only echoes). Ctrl-D must complete with status zero,
normal reclamation and `Terminal returned to EL1.`. Press Enter to clear the
guard, then inspect:

```text
terminal status
el0ctx status 0
kmap
```

Require KERNEL, no recovery guard, retained EXITED/application exit 0, no
kernel mismatches, restored idle TTBR0 and valid idle mappings. Inspect actual
fault evidence if any; do not reset it before diagnosis. Then run
`el0ctx reset 0` and `terminal console 0` to verify repeatable use; context 1
is also supported. After completion, another launch into the retained slot
must be rejected until reset.

Send basic MIDI traffic concurrently using the normal device path. Compare
existing `midi rx status <generation>`, `midi input status <generation>` and
USB observations before and after the session to establish continued service;
use an external peer for physical delivery checks. Continuous UART input may
postpone handover; large pastes are not a throughput acceptance requirement.
The [terminal guide](terminal.md#explicit-cooperative-console) documents
current client limitations and nonzero statuses.

For a diagnostic-firmware smoke check, rebuild `APP=diagnostic`, verify normal
boot and the four-entry application sequence above, and require
`terminal console` to report unavailable without changing ownership or slots.
Build/image validation is separate from these developer hardware checks.
