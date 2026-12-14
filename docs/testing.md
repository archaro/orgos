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
`APP=diagnostic` selects it explicitly. `APP=console` selects the
interactive EL0 console; all other application names reject. Validate both:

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

## Integrated EL0 console on Pi

Build/publish `make APP=console`, validate with `make APP=console userspace-check`,
copy `kernel8.img` to the Pi and boot. Require `Embedded application: console`,
normal USB startup and ordinary EL1 operation. Disable host-terminal local echo.
This focused integration run complements the standalone editor test.

1. Record `terminal status`, `el0ctx status`, `kmap`, `irq`, `page`,
   `usb devices` and `usb resources`. Preserve unrelated retained evidence;
   launch requires KERNEL ownership and an EMPTY selected slot. Run
   `terminal console 0` and require the application banner and prompt.
2. Run `help`, `echo Hello, OrgOS.`, `context`, `uptime` and `exit now`.
   Require the six local commands, literal output, context zero, formatted
   uptime from the time service, and usage for invalid exit arguments.
   Check one edited command, leading/trailing whitespace, CRLF and a short
   multiline input. Exact case-sensitive lookup and the full argument contract
   are in the [console reference](console.md#el0-local-commands).
3. Use a paced 255-character line (`echo ` plus 250 printable characters) and
   require its complete literal output across the 128-byte staging boundary.
   Overflow a command without correction (`exit` plus 252 spaces is 256 bytes):
   require a bell and discard on Enter, with no execution. In another attempt,
   Backspace or DEL must erase one visible character, clear overflow and allow
   the corrected line to execute. Rejected bytes must not reappear. Compare
   `irq` overrun counters after recovery; do not confuse UART loss with editor
   defects or claim lossless arbitrary-speed pastes.
4. Complete with `exit`. Require no further EL0 prompt, one recovery notice and
   normal reclamation. Press Enter to clear the guard, then inspect
   `terminal status`, `el0ctx status 0`, `kmap` and `irq`. Require KERNEL, no
   active guard, retained EXITED/APPLICATION_EXIT status zero, no kernel
   mismatches and valid idle mappings. Retain and investigate any actual fault.
5. A fresh `terminal console 0` must reject the retained completed slot. Explicitly
   `el0ctx reset 0`, relaunch and confirm fresh editing/output state. Complete
   normally, then launch `terminal console 1` into an EMPTY slot; require
   `context` to report one and complete with Ctrl-D. Inspect its retained status
   zero. Ctrl-D does not dispatch an incomplete line and remains available
   during overflow. Compare page/USB resources in equivalent service states;
   a normally allocated USB receive waiter is not an application leak.

For residual input, a controlled multiline sequence can use `echo BEFORE_EL0`,
`exit`, then distinctive harmless text such as `RESIDUAL_MARKER_294`.
Require no further EL0 command dispatch after completion. Do not infer that all
submitted lines reached the same 32-byte READ: only an already-consumed suffix
is abandoned by the application. Other bytes may be intentionally discarded
at handover, consumed by the EL1 delimiter guard, or arrive after the recovery
boundary. Observe the notice and guard, allow the sender to finish, then press
Enter deliberately. Text arriving after that delimiter may reach EL1; the
boundary does not authenticate a sender's intended recipient. Driver discards,
guard counts and ring overruns are separate observations. No binary UART
acceptance protocol or additional firmware mode is needed.

Perform one sustained [EL0 console/MIDI coexistence check](
midi-testing.md#el0-console-coexistence), overlapping real editing and command
execution with measured traffic. This can share a session above: arm MIDI
services at EL1 before launch and perform the command/editing checks during
the traffic interval. Record the actual directions and timing covered; local
output acceptance alone is not physical delivery.

## Focused time-service check on Pi

Use normal `APP=console` firmware. With both contexts EMPTY and healthy idle
mappings, run `ipc test` and `ipc integration` before launching. Require
the aggregate PASS including focused time cases and the existing applicable
assertions. The time transport cases use synthetic arguments under actual
application claims, not messages sent by the application client.

Record EL1 `uptime`, then run `terminal console 0`. Check `help`, `uptime`,
`uptime extra`, `UPTIME` and `uptimex`: require the actual help entry,
days/hours/minutes/seconds output, usage rejection, and exact case-sensitive
unknown-command rejection. Leading/trailing whitespace around `uptime`
is valid. Repeat uptime after a brief interval; it must progress plausibly
from startup rather than restart at admission. Run `echo STILL_RUNNING`
and `context`, then `exit`. Clear the recovery guard with Enter and compare
EL1 `uptime`, allowing elapsed time. Inspect `terminal status` and
`el0ctx status 0`: require KERNEL and retained APPLICATION_EXIT status zero.

Launch `terminal console 1` into an EMPTY slot and check `context`, `uptime`
and normal exit/recovery there too. Observe existing USB/MIDI activity with
the usual device/traffic observations during the run, then compare ownership
and resources in equivalent states. No separate diagnostic-firmware install
or full editor acceptance rerun is needed. Build/host checks do not execute
the target time diagnostic or establish physical foreground coexistence.

## Focused USB status check on Pi

Use normal `APP=console` firmware. With EMPTY slots and healthy idle mappings,
run `ipc test` and `ipc integration`; require PASS, including preserved time
checks and the USB wire cases. Synthetic arguments under genuine application
claims exercise the production transport; interactive commands separately
establish application-originated IPC and public-client decoding.

Record EL1 `usb auto status`, then launch `terminal console 0`. Run `help`,
`uptime`, `usb auto`, `usb auto status`, `usb auto status extra`,
`usb auto on`, `usb auto off`, `usb auto ports` and `context`.
Require matching status forms, the USB help entry, local usage rejection
for malformed syntax, policy permission denial for on/off in this ordinary
session, and continued interpretation.
Also reject bare `usb`, `usb automatic`, `usb auto statusx` and wrong case;
leading/trailing whitespace on valid forms remains acceptable.

Compare with EL1 allowing independent foreground progress. Where practical,
observe before/after a supported-device connection under existing admission
and ownership conditions. A counted result makes validity true; initial
status without any counted result displays `none`. Do not force counters
near wrap or require another admission while existing ownership blocks it.
Exit, clear the Enter guard and compare EL1 status/normal completion. Repeat
in a previously unused context 1 where appropriate. Require no policy change
from status or rejected on/off commands and a brief existing USB/MIDI smoke
check. Explicitly authorized mutation is checked below.

## Focused USB policy check on Pi

Record the initial enabled policy, device generations and relevant USB
resource observations. Run `ipc test` and `ipc integration` with EMPTY slots
and healthy idle mappings. `ipc test` briefly disables/enables the global
policy and restores its initial enabled setting through the normal setter.
Its restoration message does not promise restoration of pending flags or
deadlines: enabling requests reconsideration. Use a controlled operational
state and require both diagnostic PASS and successful policy restoration.

1. Launch `terminal console 0`. Require `uptime` and `usb auto status` to
   succeed, and `usb auto on`/`off` to return permission denial without
   attributable policy changes. Exit, clear the Enter guard and inspect
   retained normal completion. Explicitly reset the completed context.
2. Launch `terminal console 0 usb-policy`. Exercise on/off and explicit
   status; require applied policy, not an enumeration-completed claim.
   Reject `usb auto on extra`, `usb auto off status`, `usb auto onward`,
   `usb auto ON` and `usb auto ports` without mutation. Exit with a chosen
   policy, clear recovery and confirm it persists in EL1 `usb auto status`.
3. Reset and relaunch that slot without the option. Require GET success and
   SET denial, proving fresh launch does not inherit authority. Exercise
   authorized context 1 as appropriate. Malformed trusted launch options
   such as ID 2, duplicated `usb-policy`, `usb-policy 1`, trailing arguments
   or `usb-policy-extra` must leave admission and authority unchanged.
4. Observe continued USB/MIDI operation with automatic enumeration off;
   existing owned devices must remain owned. Where practical, connect a
   supported test device while off and enable through the authorized EL0
   session. Require later admission only under existing resource/lifecycle
   restrictions. Repeated enable must not duplicate or displace an owned
   device. Use controlled disconnect/reconnect if simultaneous admission is
   unavailable. Restore the operator's intended policy afterward.

The diagnostic uses real APPLICATION admissions and real returning syscall
claims, with synthetic test IPC arguments. It tests peer denial, grant
replacement refusal, matching/mismatched revoke, stale-instance rejection
before reconciliation and fresh grant afterward. Every borrowed claim is
completed once; incompatible substituted results are never resumed.
Normal EXIT uses ordinary application acceptance; fault and launch-failure
cleanup are source-reviewed without artificial application modes. These
checks do not replace integrated physical closure or prove hardware
enumeration merely from a successful SET.

For client-only malformed replies, a small standalone host check compiles
the actual client with a substituted IPC function after ABI staging:

```sh
cc -std=gnu17 -Wall -Wextra -Werror -nostdinc -Iuserspace/include \
  -Iobj/console/userspace/include tools/usb_status_client_test.c \
  userspace/runtime/usb.c -o /tmp/orgos-usb-status-client-test
/tmp/orgos-usb-status-client-test
```

This checks GET lengths, canonical fields, error propagation, full uint32
values and unfamiliar valid result codes, plus SET's canonical byte, single
call, empty reply and malformed-length handling. There is no framework or
firmware test mode. It does not execute target IPC, scheduler updates or
physical USB.

The diagnostic application uses the four-entry sequence above; `terminal console`
is unavailable in diagnostic firmware. Build and native checks establish software
properties; physical console and MIDI operation require the device procedures.
