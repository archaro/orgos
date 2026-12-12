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

## Focused editor verification

Physical echo does not establish completed buffer contents. One standalone
host check compiles the actual application editor and inspects completed
lines, controls, CRLF across calls, multiple lines, exact capacity, overflow
rejection, Backspace/DEL correction and recovery, Ctrl-D and buffer boundaries:

```sh
cc -std=c17 -Wall -Wextra -Werror tools/console_editor_test.c \
  userspace/applications/console/editor.c -o /tmp/orgos-console-editor-test
/tmp/orgos-console-editor-test
```

This has no firmware test mode, kernel mock, framework or generated metadata.
It establishes editor semantics, not UART timing or physical presentation.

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
Check the editing banner, printable input, Tab as one space, both Backspace
and DEL, and deletion on an empty line without erasing the prompt. Exercise
empty/whitespace-only lines, CR, LF and CRLF: exactly one prompt per completed
line. Send CR then LF separately, with a pause, and a small paste containing
several lines. Verify the local commands:

```text
help
help extra
echo Hello, OrgOS.
echo Hello   world
echo
context
context extra
helpful
HELP
uptime
exit now
```

Require help from the actual four-command table, literal echo, context ID zero,
usage for invalid arguments, and `No such command.` for unknown names (including
`hel`, `helpful`, `HELP` and privileged `uptime`). Check empty/whitespace-only
lines, leading/trailing whitespace and literal quotes/backslashes. A paced
255-character line (`echo ` plus 250 printable characters) must echo the full
250-character remainder across presentation-buffer boundaries.

Use paced input for the 255/256-byte boundary: exactly 255 characters are
valid; a 256th acceptable character rings once and further ordinary characters
are ignored. Without correction, Enter must print the discard notice and one
prompt, then permit a fresh ordinary line. In a separate attempt, press
Backspace after the bell: one visible character must disappear immediately.
Replace it and complete the corrected command; require its edited contents to
execute normally with no discard notice. Repeat using DEL and with several
rejected characters: one deletion must still erase one visible character and
restore editing. Refill and overflow again to verify a fresh bell. Rejected
characters must never appear in the completed command. Use `exit` followed by 252
spaces (256 characters total) as an overflow case: require a discard notice
and continued operation when completed without correction, never automatic
truncated command execution. Before launch and after recovery, compare `irq`
UART overrun counts around representative pastes;
input loss accompanied by increased overruns is distinct from editor defects.
Do not use a full-speed long paste as proof of the logical boundary.

Send a controlled multiline sequence `echo before`, `exit`, `echo after`.
Require output for `before`, then normal completion with no `after` command
execution and no additional EL0 prompt. Later bytes in the same 32-byte READ
are intentionally abandoned. Valid `exit` must complete with status zero,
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
must be rejected until reset. Launch `terminal console 1` into an EMPTY slot,
run `context` and require identity one, then complete with Ctrl-D. On further
explicit launches, verify Ctrl-D from an ordinary partial line and overflow;
it must not deliver incomplete input. Retain status zero in each case.

Send basic MIDI traffic concurrently using the normal device path. Compare
existing `midi rx status <generation>`, `midi input status <generation>` and
USB observations before and after the session to establish continued service;
use an external peer for physical delivery checks. Continuous UART input may
postpone handover; large pastes are not a throughput acceptance requirement.
The [terminal guide](terminal.md#explicit-cooperative-console) documents
current client limitations and nonzero statuses. Ordinary interpreter behaviour
is observable here; no separate command-test framework or firmware mode is
required. The standalone editor test remains unchanged.

For a diagnostic-firmware smoke check, rebuild `APP=diagnostic`, verify normal
boot and the four-entry application sequence above, and require
`terminal console` to report unavailable without changing ownership or slots.
Build/image validation is separate from these developer hardware checks.
