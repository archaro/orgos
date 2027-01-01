# Console operation

The independently linked EL0 console starts automatically when
`BOOT=console`. Use UART 115200/8N1, no local echo and no flow control.
Commands are case-sensitive complete words. There is no shell expansion,
quoting, chaining, redirection, pipe or privileged fallback interpreter.

The editor accepts up to 255 characters. Backspace/DEL edits, Tab becomes a
space and CR/LF terminates input. Ctrl-D completes the instance. `exit`
returns zero and `restart` returns 64; fresh instances start at the prompt
without another Enter. Wait at least two seconds between intentional rapid
replacements to avoid the supervisor's short-run cutoff.

After each input batch and completed presentation, the console blocks on
terminal readiness, with independent automatic MIDI input/generation conditions
when active. An idle prompt does not continuously issue empty reads.
`process status SLOT` shows retained `blocks`; the active wait is normally cleared
while the console observes itself. After leaving the prompt idle, that count
confirms prior blocking. See [MIDI work](midi-work.md) for independent activities.

## Command groups

| Command | Purpose |
| --- | --- |
| help, echo TEXT | Local help and literal output |
| context, uptime | Live process slot and time since boot |
| application list, application status NAME | Embedded catalogue |
| process list, process status SLOT | Copied exact process observations |
| memory, physmem, page | Memory inventory and allocator accounting |
| fdt, cache, kmap | Firmware, cache and mapping observations |
| irq, irq arm, irq clear, irq status | IRQ/watchdog evidence and control |
| pci, pci msi mode | PCIe and MSI/dispatch observations |
| terminal | Ownership and handover observations |
| supervisor status, supervisor previous | Recovery state and last outcome |
| usb | USB observations, policy and retained requests |
| midi | Logical resources, I/O, verification and generation |
| restart, exit | Complete this console instance |

Subcommands print their usage on malformed arguments, without mutation.
`help` lists the authoritative local registrations. Observation and control
commands require their independent grants; terminal ownership alone grants
no administrative rights. `process` does not launch or control another
process. Process IDs range over configured capacity, not only zero/one.

Useful observations:

```text
application list
process list
process status 0
page
kmap
supervisor status
usb devices
midi port list
pci msi mode
```

`irq arm`/`clear` and policy requests are deferred: inspect request status
rather than assuming submission completed the operation. Historical IRQ and
supervisor values describe their captured original instance even if a root
or physical page has since been reused. Raw addresses require the memory
observation grant. `kmap audit start|stop|status` controls the independent
mapping instrument; `pci msi mode on|off` controls MSI servicing policy.

USB operations and their exact selectors are described in
[USB requests](usb-hardware-requests.md). For MIDI, see
[resources](midi-resources.md), [I/O](midi-io.md) and
[verifier/generator](midi-work.md). After replacement, reacquire opens and
sessions; matching logical definitions and global policy can persist.

Command parsing and presentation live in
[the console application](../userspace/applications/console/commands.c).
