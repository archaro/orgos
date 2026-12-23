# Console and recovery interfaces

Ordinary commands run in the EL0 console through structured public clients.
The default console starts automatically; see
[supervision](console-supervisor.md). The EL1 editor is retained only for
deliberately selected development recovery (`FIRMWARE=development DIAG=none
RECOVERY=on`). Its complete command inventory is `help`, `uptime`,
`terminal console`, `terminal recovery`, and application-only `el0ctx
application start`, `el0ctx resume`, `el0ctx reset`. `help` describes these
actual entries. Development test commands are absent from both firmware
environments.

`console_output.c` supplies trusted boot, exception, invariant and panic
output independently of the editor. `console.c` retains temporary editing
and recovery dispatch; `console_session.c` remains a consumer of independent
application lifetime/authority mechanisms. Development procedures use
trusted build selection, not a UART command parser; see the complete
[procedure catalogue](development-diagnostics.md).

`terminal console [0|1] [usb-policy] [memory-observe] [irq-control]
[audit-control] [midi-policy] [msi-control] [usb-hardware]
[midi-provision]` retains the accepted launch/grant interface. Reset refuses
unreclaimed resources. Resume admits only an APPLICATION workload. No
recovery command selects a diagnostic frame or invokes a test. The default
application is `console`; `APP=diagnostic` selects the ordinary example.

EL0 accepts 255 ASCII characters, converts Tab to space and supports
Backspace/DEL, CR/LF and split CRLF. Reads process at most 32 input bytes;
output is locally coalesced and uses bounded application work checkpoints.
Ctrl-D or `exit` returns through application EXIT and terminal reclamation.
EL1 overflow remains sticky until Enter. The recovery delimiter guard
prevents application-tail input from becoming an EL1 command. Cursor keys,
escape sequences and Unicode are unsupported.

## EL0 local commands

| Command | Behaviour |
| --- | --- |
| `help` | List local commands and descriptions from the actual command table |
| `echo [text]` | Print the literal argument remainder followed by CRLF |
| `context` | Query the public syscall and display the trusted full-width context ID |
| `uptime` | Display elapsed days/hours/minutes/seconds via the time service |
| `usb auto [status|ports|on|off]` | Scheduler status, cached decisions, existing policy |
| `usb [state|events|topology [detail]|devices]` | Controller and logical discovery |
| `usb enumstate record N` | Incarnation-qualified attempt evidence |
| `usb hubirq` / `usb hubports cached` | Retained receiver / cached notification evidence |
| `usb enumerate port N` / `usb recover G` | Adopt hardware request with independent `usb-hardware` grant |
| `usb hubports` / `usb lifecycle port G` | Adopt per-port live hardware refresh requests |
| `usb requests` / `usb request status\|timing\|ack PORT ID` | Retained discovery, outcomes, timing and acknowledgement |
| `usb changes [status|dump]` | Bounded non-consuming retained history |
| `usb resources` / `usb transfers G` | Capacity and restricted ownership |
| `usb recover status G` / `usb lifecycle status G` | Passive eligibility/progress |
| `usb test midiin status G` | Passive transport receiver statistics |
| `midi port list` / `midi port status ID` | Definitions and own resources |
| `midi port bind ID in\|out G C` / `midi port clear ID` | Provisioning grant |
| `midi port open ID` / `midi port close ID` | Own logical permissions |
| `midi port resources` / `midi port resource R` | Recover/inspect own IDs |
| `midi port close resource R` | Release one exact retained incarnation |
| `midi port read ID` / `midi port write ID hh ...` | Own MIDI I/O |
| `midi port sysex ...` | Own bounded sessions; see [I/O](midi-io.md) |
| `midi cleanup CTX INSTANCE` | Memory-observation grant; aggregate only |
| `midi port change ID` | Current binding; shared history is not consumed |
| `midi port dequeue ID` | Provisioning-authorized shared history dequeue |
| `midi auto [status|detail|on|off]` | Aggregate attachment policy; independent mutation grant |
| `midi rx status G` / `midi input status G` | Restricted receiver/cable counts |
| `midi output status G` / `midi output losses` | Acceptance, confirmation and loss |
| `memory` | Cached startup and public aggregate memory information |
| `fdt memory` | Firmware inventory; detailed records require a grant |
| `physmem` | Processed inventory; detailed records require a grant |
| `page` | Live allocator geometry and authoritative counts |
| `fdt [dma]` | Cached metadata and firmware DMA description |
| `cache` | Cache geometry and authorized register values |
| `irq [arm|clear|status]` | IRQ/watchdog counters, evidence and narrow control |
| `el0ctx status [0|1]` | Execution, lifetime and reclamation observations |
| `terminal [status]` | Handover/RX evidence and authorized owner identity |
| `kmap [audit [status|start|stop]]` | Mapping geometry and global audits |
| `pci [dma|interrupts|msi [irq|mode [on|off]]]` | PCIe/MSI observations and authorized MSI mode |
| `supervisor [status|previous]` | Read current supervision and retained exact-instance evidence |
| `exit` | Return zero through normal EXIT; automatically replace when safe |
| `restart` | Return signed status 64; automatically replace when safe |

Command names match exactly and case-sensitively: `HELP`, `hel` and `helpful`
produce `No such command.`. Leading whitespace and all whitespace separating
the command from its argument remainder are skipped. Empty/whitespace-only
lines produce only a fresh prompt. `help`, `context`, `uptime` and `exit`
accept trailing whitespace but reject other arguments with `Usage: <command>`;
usage and unknown commands leave the session running.

`echo` preserves internal and trailing spaces after the initial separator.
Quotes and backslashes are literal; there is no quoting, escape processing,
expansion, chaining, redirection, pipes, globbing or argc/argv parsing. `echo`
with no text prints an empty line. Commands use explicit CRLF and the existing
128-byte presentation staging buffer, including output larger than that buffer.

`context` displays `Execution context: 0` or `1` for the selected live context;
zero is valid. A syscall error displays `Context identification failed.` without
printing an unverified identity. No launch argument or memory address supplies
this identity.

A valid `exit` flushes output, prints no further EL0 prompt and stops
processing later bytes in the same input batch. Ctrl-D remains an
independent completion control, including during overflow. Reclamation preserves the kernel receive-epoch boundary. Replacement
instances start directly at the prompt without an extra Enter. Delayed
input after that boundary cannot be distinguished from new input.
Previous-instance evidence remains available through `supervisor previous`;
raw fault/watchdog addresses require memory-observation authority.

`uptime` uses `orgos_get_uptime()` and formats whole seconds locally, for
example `OrgOS uptime: 2h 14m 36s` or `OrgOS uptime: 1 day, 2h 14m 36s`.
The origin remains OrgOS startup across application launches. Permission
denial, unavailable service/operation and other query errors have distinct
messages and leave the interpreter running when presentation succeeds.
No unverified value is printed; output failure retains OUTPUT_ERROR.

The table and handlers live in application-local `commands.c`; they use the
existing output callback and public runtime. Shared-source formatting uses
the checked sink interface, stopping on presentation failure and preserving
COMMAND_OUTPUT_ERROR through the existing session exit path. The 128-byte
application staging buffer still owns batching and final flush. Argument
helpers in application-private `args.h` match complete tokens/subcommands
and check decimal/hexadecimal overflow without privileged dependencies.
The trusted EL1 uptime command
remains available through the same authoritative timer mechanism. Unknown
commands are never forwarded to EL1.

`usb auto` and `usb auto status` use the same public read-only USB status
client, displaying enabled/pending flags, uint32 counters and the last
counted result, or `Last result: none` when invalid. Pending is scheduler
bookkeeping rather than a hardware-busy indication. All formatting is local
with CRLF. Leading/trailing whitespace is accepted; words match exactly
and case-sensitively. Malformed policy syntax makes no mutation call.
Permission denial, unavailable service and query errors have distinct
messages and leave the session running when presentation succeeds.
[USB and MIDI observations](usb-midi-observations.md) describe the expanded
EL0 command inventory, disclosure boundaries and cached versus live views.

`usb auto on` and `usb auto off` use the public setter. They require the
entire exact subcommand: `on extra`, `off status`, `onward` and `ON`
produce usage without a mutation call. An ungranted development launch
receives `USB policy permission denied.`; the automatically started console
has an explicit required policy grant. Both launch forms use the same
application image. No local permission flag substitutes for kernel
authorization. Success prints `USB auto enumeration: ON` or `OFF`, without
claiming enumeration completion. Unavailable operations and other failures
have distinct messages and leave the interpreter running when output
succeeds. Failure does not promise that policy is unchanged; use an
explicit status query if needed. No retry or compensating mutation is
automatic. Successful policy persists after exit.

## UART interfaces and receive accounting

`src/uart.h` supplies trusted kernel interfaces; applications do not link
against the driver. Core 0 runs one foreground receive consumer and
serialised output producers. The deliberately enabled EL1 recovery editor
may consume input when KERNEL owns the terminal. Production never polls
that editor. Authorized console IPC is the receive consumer during
application ownership. IRQ handling alone reads the hardware receive data
register and publishes bytes into the existing 256-byte ring, with 255
usable entries. A full ring drops incoming bytes, retaining queued order.

`uart_try_getc(uint8_t *value)` returns false for NULL or an observed empty
ring without changing the destination or consumer index. Otherwise it
returns the oldest complete unsigned byte and advances the consumer once.
It never waits. Input can arrive immediately after an empty observation.


The IRQ stores a payload and executes `dmb ish` with a compiler memory
barrier before publishing the producer index. The consumer observes that
index, executes `dmb ish` before reading payload, then another before
publishing the advanced consumer index. This orders publication, payload
access and slot reuse under the single-core IRQ/foreground model; it is
not a portable SMP queue.

`uart_try_putc(uint8_t value)` observes TXFF exactly once. Full returns
false without writing; otherwise it writes the raw unsigned byte and
returns true. It does not translate LF, poll, retain bytes or establish
physical transmission/external delivery. `uart_putc(char)` converts through
uint8_t and repeatedly tries until accepted. Trusted blocking output
can wait indefinitely when UART progress is unavailable. Console
CRLF conversion and input editing remain above these raw primitives.

`uart_rx_discard_pending()` is a trusted foreground mechanism, not a
terminal ownership operation. It uses the existing kernel IRQ helper to
save DAIF and briefly mask all exception classes. It snapshots both ring
indices, advances only the consumer to the producer, and counts exactly
that queued extent. A compiler barrier and `dmb sy` order this discard
before one hardware RXFE observation. It restores the original DAIF,
including an already masked IRQ, and returns the observed empty flag.
It never reads hardware receive data, clears interrupt conditions, resets
the producer or loops waiting for quiet input.

True is a possible handover boundary; later arrivals are a subsequent
receive epoch. False means hardware input remains pending, so a future
caller must allow IRQ/foreground progress before trying again. Continuous
traffic can prevent an empty observation. An IRQ after mask restoration
can append data before the function returns, including after true.
The [terminal ownership coordinator](terminal.md) uses this mechanism for
bounded handover. No command exposes unrestricted raw UART discard.

`uart_rx_overruns()` counts software-ring incoming drops.
`uart_rx_discards()` separately counts intentionally discarded software
bytes. Both are unsigned 32-bit observations wrapping modulo 2^32. Neither
counts unmeasured hardware receive losses; a nonempty hardware observation
does not count those bytes as discarded. `irq` reports both counters.

Nonblocking calls bound driver work, not absolute elapsed time or hardware
health. The existing RX IRQ still drains until hardware RXFE without an
iteration limit. Native simulation cannot establish physical UART timing,
interrupt delivery or AArch64 memory-ordering correctness.

## Privileged mechanisms and development verification

Memory, IRQ, mapping, PCIe, USB, MIDI and lifecycle observations/controls
remain available through the documented EL0 clients and live grants. Native
service implementations, synchronous quirk initialization and typed hardware
primitives remain authoritative. Native ordinary USB/MIDI command routing,
console handles/SysEx arrays, copied-event formatting and all diagnostic
command dispatch have been removed.

[Fixed development procedures](development-diagnostics.md) reconcile the
previous command inventory, document each retained test's real execution
and ownership requirements, and give build/boot invocation and teardown.
Synthetic and physical tests remain distinct. Temporary EL1 recovery and
editing are deliberately retained for explicit development recovery; their
presence is not evidence of complete interpreter removal.
