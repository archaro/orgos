# Bootstrap and foreground execution

The Raspberry Pi firmware loads the raw image at PA `0x80000`. Core zero
enters the AArch64 EL1 bootstrap. Other cores do not run normal kernel work.
The linker reserves a 16 KiB kernel stack and bounds the complete image,
including NOLOAD storage, below physical `0x01000000`.

Bootstrap assembly validates the FDT extent before clearing BSS/table
storage, creates provisional mappings and branches into the high kernel.
The temporary lower bootstrap mapping is then retired. Initialization
relocates the FDT, builds the physical inventory and permanent MMU mapping,
initializes the allocator, IRQ/watchdog mechanisms and USB infrastructure,
then applies console boot policy.

TTBR1 maps kernel code, data, stack, RAM aliases and device windows. TTBR0
selects the empty idle hierarchy or an exact factory-owned user hierarchy.
Kernel instructions, vectors and C exception handlers execute high.
The kernel uses a static large code model without PIC/PIE or runtime
relocation. Ordinary applications are linked separately at fixed low VAs.

## Foreground execution

Normal work is serialized in `src/main.c`. Each iteration services USB/MIDI,
instance reclamation, control requests and console supervision, followed by
one round-robin scheduling opportunity and immediate console outcome observation.
The scheduler enters at most one launched ordinary application and completes
its applicable synchronous syscall. Fixed non-console development procedures
retain exclusive trusted entry instead. Application presentation and
input checkpoints allow foreground work between bounded application steps.

IRQs record/acknowledge their architectural source. They do not run the
whole USB service loop, execute application IPC handlers or select arbitrary
applications. The event ring has one foreground consumer. An EL0 watchdog
expiry returns through a trusted high continuation; policy then yields or
terminates the exact instance. Routine quantum expiry preserves the raw PC,
full frame and thread pointer without forensic capture; fatal exhaustion and
independently armed IRQ observations retain their existing evidence paths.

There is no EL1 preemption, multicore service execution or
general EL0-to-EL0 IPC. Foreground code and ownership tables are not
reentrant. USB command/control adapters can still wait synchronously in
EL1; the application watchdog does not bound those calls.

The source boundaries are [entry assembly](../src/boot.S),
[initialization/loop](../src/main.c), [linker layout](../link.ld),
[exceptions](../src/exceptions.c) and [IRQs](../src/irq.c).
