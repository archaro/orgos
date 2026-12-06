# Raspberry Pi diagnostics

Build and publish the selected firmware as described in
[building and running](testing.md). Install `kernel8.img` on the Pi boot
partition and cold boot. Require the selected `Embedded application`
identity, normal USB startup and `Console ready.`.

Run commands at the OrgOS prompt. Aggregate diagnostics require both
contexts EMPTY and idle mappings; do not discard an unrelated workload to
make a diagnostic start. Commands reset only the instances they own.

## Kernel and mappings

```text
memory
fdt memory
physmem
page
kmap
kmap test
svc
el0
el0ctx status
```

`kmap` must report the high kernel regime and empty idle TTBR0. The mapping,
SVC and serial EL0 diagnostics must pass with zero mismatches. Compare the
boot image reservation, physical inventory and allocator accounting using
the current boot's values. Kernel storage, firmware reservations, runtime
allocations and mapped RAM are distinct quantities.

## Acceptance application

Build with `make APP=acceptance`, install and cold boot. Run:

```text
el0ctx application test 0
el0ctx application test 1
el0ctx application execution
el0ctx application termination
el0ctx application runtime
el0ctx application startup
syscall test
usermem test
ipc test
ipc integration
el0ctx status
kmap
page
usb devices
usb resources
```

Require PASS with zero failures from available aggregates. Startup must
report UNAVAILABLE because it belongs to runtime_test. The wrapper command
finishes context 0 with -17 and context 1 with 23, each verified 0xff. The
termination command exercises zero, positive, negative and signed-extreme
statuses. Final contexts must be EMPTY, service ownership released and
idle TTBR0 restored. USB resources must describe healthy current owners.

## Ordinary C runtime application

Build with `make APP=runtime_test`, install and cold boot. Run:

```text
kmap test
el0ctx application test 0
el0ctx application test 1
el0ctx application startup
el0ctx application execution
el0ctx application termination
el0ctx application runtime
el0ctx status
kmap
page
usb devices
usb resources
```

Generic mapping/admission checks and startup must pass. Acceptance-only
execution, termination and runtime commands must report UNAVAILABLE.
Startup checks memory functions, ordinary IPC, independent state and direct
restart. It reports context 0 twice with -23 from main and context 1 with
0 from explicit exit, then leaves both EMPTY and idle mappings restored.
Return to `make APP=acceptance` for normal published development firmware.

## Cooperative contexts and faults

`el0ctx start ID` runs the diagnostic calculation in either slot; explicit
resume advances one bounded slice. Normal completion is result 42 after
five yields. The fault, cross and alias variants select owned protection
faults. Inspect the retained fault using status, then reset that instance
before restarting it. A fault is not successful application completion.
See [contexts](el0-contexts.md) for syntax and lifecycle rules.

## Interrupt observation

Type commands separately after each prompt:

```text
irq arm
uptime
irq
```

Require an observed EL1h interrupt with a high vector, handler and stack,
correct translations and completed handler/EOI. With incoming MIDI traffic,
arm immediately before an application aggregate to attempt an EL0 sample:

```text
irq arm
el0ctx application startup
irq
```

Use the startup command only in runtime_test firmware. An EL0 sample must
show an interrupted PC in actual user code, its owned root and completed
EOI. NOT OBSERVED is not PASS. The observer does not force delivery or
provide preemption.

## UART console smoke check

Use the normal acceptance firmware. Cold boot and require the acceptance
image identity, normal startup output and `Console ready.` with `OrgOS>`.

Enter `help` and `uptime` normally. Send `uptime\r\n` from the terminal:
require one command response and one prompt, with no extra blank command.
Type a misspelling, correct it with backspace and DEL, and execute `uptime`.
Check input echo, tab-to-space editing and ordinary CRLF output positioning.
An overlong line must report discard without executing its truncated text.

Run `irq arm`, then `uptime`, then `irq`, separately after each prompt.
Require an observed EL1h UART IRQ with completed EOI and valid high kernel
evidence. Record the UART RX overrun and discard counters. Ordinary input
must not increment intentional discards before terminal handover tests.
Compare overruns before/after a short normal-input run rather than assuming
a zero lifetime counter.

Inspect `usb devices`, `usb events`, `usb resources` and `midi port list`.
With the supported MIDI interface connected, send a few known MIDI messages
and check receive/port counters using the current generation and existing
MIDI procedure. Require continued input and USB/MIDI service while typing.
This is a foreground smoke check, not terminal IPC or physical handover
acceptance. Simulated discard coverage does not replace later handover
hardware checks.

## Terminal ownership and recovery

Use normal acceptance firmware. Cold boot, verify ordinary `uptime` input,
then run:

```text
terminal status
el0ctx status
irq
terminal test 0
```

Require initial KERNEL ownership with no guard and an EMPTY selected slot.
The test refuses an occupied slot; do not erase unrelated context evidence
to make it run. Expect GRANT_PENDING with a nonzero instance, then
APPLICATION for five seconds, with no ordinary prompt after the command.
While APPLICATION is displayed, paste `uptime` followed by Enter and type
some partial text. There must be no echo, command response or EL1 prompt.
USB/MIDI service continues through the normal loop during this interval.

Expect RECLAIM_PENDING, test-owned EMPTY cleanup, and the recovery notice.
Stop sending input if reclamation is delayed: continuous traffic may keep
the hardware FIFO nonempty. No reproducible FIFO timing is required.

After `Press Enter to resume diagnostics.`, type `help` and press Enter.
It must be discarded without echo or the help listing. Require one fresh
prompt. If CRLF is sent, its LF must not produce a second prompt. Now run:

```text
uptime
terminal status
irq
el0ctx status
kmap
usb devices
usb resources
midi rx status 1
```

Use the actual device generation instead of 1 when different. Require
ordinary input restored, KERNEL/no guard, selected slot EMPTY, idle TTBR0
and healthy USB resources. Driver discards can increase from the bytes
typed during ownership; guard bytes must increase separately. Compare
overruns with their starting value. Repeat with `terminal test 1` if desired.

For a basic MIDI smoke check, compare receiver counters before/after a
few incoming messages while typing, optionally during the five-second
interval. No logical port means idle-discard counts can rise normally.
Manual timing limits what this check proves; native tests cover exact
boundary interleavings. This diagnostic does not execute application
instructions or prove physical EXIT/fault recovery, terminal IPC or binary
external transmission.

## Raw console IPC acceptance

Cold boot normal acceptance firmware and run:

```text
terminal status
el0ctx status
terminal ipc 0
```

Require KERNEL ownership and an EMPTY selected slot initially. Instructions
and GRANT_PENDING appear before handover. Wait for the application-origin
marker `EL0 console IPC: READY`, then send exactly `uart` WITHOUT Enter.
Input is raw and not echoed; ordinary EL1 command consumption is disabled.
The marker is application output, not a trusted diagnostic imitation.

Expect `Console IPC acceptance: PASS`, a test-owned EMPTY cleanup and the
EL1 recovery notice. PASS includes resumed application status/count/guard
and actual input checks, plus the first-NOP synthetic-argument transport
checks. The diagnostic accumulates fragmented input and handles partial
or zero output progress. It stays quiet during the actual exchange.

After `Press Enter to resume diagnostics.`, press Enter once. Require one
fresh prompt (including when the terminal sends CRLF), then run separately:

```text
ipc test
ipc integration
terminal status
el0ctx status
kmap
irq
usb devices
usb resources
```

Require both IPC aggregates PASS, KERNEL/no guard, EMPTY test-owned slots,
idle TTBR0 and healthy USB resources. Compare UART overruns with the boot
baseline; ring and recovery-guard discards are separate observations.
With the supported MIDI source, compare `midi rx status G` before/after a
few incoming messages while typing or during the exchange. Substitute the
actual device generation for G. Idle drops are normal without an open
logical port. No paced MIDI test is required for this smoke check.

If input is mistyped or the cooperative workload reaches 30 seconds or
30,000 entries, expect FAIL and the same reclamation/guard path. A pending
grant cancels after ten seconds; continuous input can delay reclamation,
so stop sending bytes until recovery completes. These limits cannot
interrupt an application that never traps.

Exact FIFO-full timing and binary edge cases are simulated. Visually
observing this marker and passing input checks is focused physical UART
evidence, not comprehensive external binary capture or physical EXIT/fault
recovery. Those remain separate terminal-service acceptance checks.

## Public console API acceptance

Use normal acceptance firmware. Cold boot, confirm ordinary console input,
and run separately:

```text
terminal status
el0ctx status
terminal api 0
```

Require KERNEL ownership and an EMPTY selected slot initially. Wait for the
application output `EL0 console API: READY`, then type exactly `api!`
WITHOUT Enter. Expect no input echo. Require `Console API acceptance: PASS`,
test-owned EMPTY cleanup and the recovery notice. PASS includes resumed
status/count/input/guard verification and six independently observed
empty/error calls; those calls occur before the marker without UART effects.

Press Enter once at the recovery notice and require one fresh prompt,
including CRLF handling. Then run:

```text
terminal api 1
```

Again send `api!` without Enter after its marker, require PASS and press
Enter to clear the recovery guard. Preserve the independent raw regression:

```text
terminal ipc 0
```

After `EL0 console IPC: READY`, send `uart` WITHOUT Enter. Require PASS and
clear its delimiter guard, then inspect:

```text
terminal status
el0ctx status
kmap
irq
usb devices
usb resources
```

Require KERNEL/no guard, test-owned slots EMPTY, idle TTBR0 and healthy USB
resources. Compare UART overruns with the starting count. Ring discards
and editor guard bytes are separate intentional consumption. For a MIDI
smoke check, compare `midi rx status G` before/after a few incoming messages
while typing or during the exchange, using the actual generation G.

Both exchanges retain the cooperative 30-second/30,000-entry limits and
reclaim on failure; neither preempts nontrapping application code. If a
handover remains pending, stop sending input to allow an empty boundary.
Exact FIFO-full/zero progress is covered by simulation. Comprehensive
binary capture, actual owner EXIT/fault recovery and sustained MIDI
coexistence remain separate service acceptance work. These tests finish
through the final NOP convention, not normal application EXIT.

## Integrated terminal service acceptance

Use only normal acceptance firmware. Cold boot; inspect `terminal status`,
`el0ctx status`, `kmap`, `irq`, `usb devices` and `usb resources`. Require
KERNEL/no guard, both slots EMPTY and valid idle mappings. Record UART
overruns/discards and USB/MIDI counters before measurement. Preserve any
unrelated retained context evidence rather than resetting it to make a test
start. The command refuses occupied slots.

Close PuTTY (or any other UART reader). On the development computer install
the optional host-only dependency: `python -m pip install pyserial`.
Choose the actual serial device, such as COM3 or /dev/ttyUSB0. The utility
uses 115200 8N1, no flow control, newline conversion or local echo. Run each
command separately, with a fresh capture filename:

```sh
python tools/terminal_acceptance.py -p COM3 --case exit -o exit.bin
python tools/terminal_acceptance.py -p COM3 --case fault -i 1 -o fault.bin
python tools/terminal_acceptance.py -p COM3 --case reset -o reset.bin
```

The tool sends the firmware command itself. Binary cases wait for the
application's READY marker, send exactly `41 00 0d 0a 7f 80 ff 1b`, and
compare the entire `<BIN>` + payload + `</BIN>\r\n` response, without skipping
unexpected bytes. The first owner READ waits unclaimed; the peer's denied
READ runs only after input is observed queued, without consuming it.
The tool appends non-delimited harmless `uptime` residual text after the
binary input, or after the final MIDI acknowledgement. It is outside the
eight-byte application input. Reset sends that text after its command,
during the grant transition. Its discard must not become an EL1 command.

Require Pi PASS, live-peer PASS for binary cases, automatic reclamation,
EXIT -73 with direct-restart PASS, or exact owned text-store fault evidence
(ESR 0x9200004f). Reset must show stale replacement PASS and automatic
reclamation. No ordinary consumer runs during its narrowly deferred
reset/admission/first-claim interval. Synthetic lifecycle records are not
used by these target diagnostics.

The tool also sends `uptime` text into the recovery guard, requires no echo
or dispatch and exactly one CRLF-aware prompt, then executes ordinary uptime
successfully. Raw capture files preserve binary and diagnostic evidence.
Existing files are refused. Missing/extra/mismatched bytes, deadlines and
Pi FAIL return failure. On failure, preserve the capture, wait for bounded
diagnostic cleanup, stop continuous input and use Enter to recover in the
terminal. Do not open a second UART reader while the tool owns the port.

For sustained MIDI coexistence, configure and arm the existing verifier
as described in the
[combined MIDI procedure](midi-testing.md#terminal-coexistence).
With it armed and quiet, run input-only or simultaneous output:

```sh
python tools/terminal_acceptance.py -p COM3 --case midi -o midi.bin
python tools/terminal_acceptance.py -p COM3 --case duplex -o duplex.bin
```

These are separate runs: save results, then rearm/reset the verifier before
another. Duplex starts the existing OUT-port-2 generator for 600 messages
at 100/s just before handover; no generator may already be running. Start
external MIDI capture before invoking duplex. After the utility reports
binary verification, start the six-second paced input producer promptly in
another host terminal. The application keeps making actual READ calls until
the tool sends `done` after its hold interval. Increase the hold interval
for normal host interaction if needed, staying below the 60-second firmware
deadline. No timer or blocking-I/O syscall is added.

Require overlap samples/progress span and ACK polls, not merely a final
MIDI total. Duplex requires 500 output acceptances after ACK polling begins;
output completed while waiting for binary input cannot pass. Then freeze the
verifier and inspect queues/losses and USB completions; compare externally
captured output separately. Input-only
PASS does not prove physical output. If simultaneous hardware is unavailable,
record that limitation and perform input coexistence plus the existing
separate physical output check, without claiming bidirectional closure.

Reopen the normal terminal after each tool closes. Preserve existing focused
commands (`terminal test`, `terminal api` for both slots, `terminal ipc`) and
run the applicable architectural regression individually:

```text
ipc test
ipc integration
syscall test
usermem test
el0ctx application execution
el0ctx application termination
el0ctx application runtime
terminal status
el0ctx status
kmap
irq
usb devices
usb resources
```

Require all available aggregates PASS, KERNEL/no guard, test-owned contexts
EMPTY and valid idle TTBR0. Compare UART overruns separately from intentional
ring discards and guard bytes; manually timed counts need not be exact.
Record actual MIDI/USB generations/resources and final drained states.
No runtime_test firmware installation or physical-capacity fixture is
required. Close service acceptance only after these new physical checks
have actually passed; native tests cannot establish external communication.

## Mapping audit timing

```text
kmap audit start
ipc integration
kmap audit stop
kmap audit status
```

The report covers complete public mapping audits while interrupts are
masked, including counter-read cost. It excludes root-switch checks and
lock/unlock overhead. It does not measure complete syscall latency.

## USB and MIDI

Inspect `usb devices`, `usb resources`, `usb events` and `midi port list`.
Use actual current generations, cables and logical port IDs. The
[MIDI guide](midi-testing.md) describes logical-port traffic, paced output,
receive verification and physical bidirectional checks. Local queue
acceptance is separate from USB completion and external reception.

Direct transport and DMA diagnostics require an eligible generation and
unclaimed endpoints. They must not drain another consumer, discard an
active claim or release uncertain DMA. See the [console reference](console.md)
and [address contracts](address-spaces.md).
