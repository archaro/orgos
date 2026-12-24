# Application execution interruption and watchdog

Development invocation uses the [fixed procedure catalogue](development-diagnostics.md).
Privileged UART diagnostic commands are retired. Build and cold boot the
named procedure; retain its original preconditions and outcome distinctions.
Ordinary EL0 service clients do not invoke privileged diagnostic execution.

Every APPLICATION execution entry has a trusted 10,000 microsecond budget.
An owned timer expiry saves the interrupted state and returns control to
the kernel. Foreground policy then terminates that application through the
existing instance lifetime mechanism. There is no scheduler, runnable queue,
resumable preemption, automatic restart or public configuration operation.
Fixed DIAGNOSTIC workloads and the serial `el0` test retain their explicit
execution contracts and do not arm this watchdog.

## Timer and route

The source is core 0's EL1 non-secure physical Generic Timer:
`CNTPCT_EL0`, `CNTFRQ_EL0`, `CNTP_CVAL_EL0` and `CNTP_CTL_EL0`. The separate
BCM system counter remains the source for existing uptime and polling
delays. Reading either counter alone establishes no interrupt delivery.

The [BCM2711 peripheral manual, section 6.3, Figure 7][bcm] routes the
per-core non-secure physical timer to GIC PPI 30. This uses the existing
GIC-400 CPU interface, with core-local banked enable/pending state and no
SPI target mask. Initialization disables/clears only this PPI, sets priority
0x80, and verifies level configuration and accessible priority readback.
UART0 and PCIe MSI retain priority 0xa0 and their existing routes. Interrupt
security grouping remains firmware-owned; OrgOS does not attempt to alter
Secure-state policy. The [GIC architecture specification][gic], sections
4.3.5-4.3.8, describes these banked enable/pending registers.

Boot from EL2 already enables EL1 physical timer access through CNTHCTL_EL2
and selects non-virtualized EL1 execution. Direct EL1 firmware entry must
provide equivalent access. Initialization restricts EL0 counter/timer access
through CNTKCTL_EL1, reads the counter frequency and disables the timer.
An invalid frequency or inaccessible PPI configuration prevents APPLICATION
execution; trusted diagnostics and the EL1 console remain available.
Configuration success is not a claim of observed timer delivery.

The [Arm Generic Timer guide][timer], sections 3.2-3.4, describes the
physical comparator and interrupt control. The source is deasserted before
GIC completion. Disabled timer ISTATUS is not used as evidence of expiry;
the [CNTP_CTL_EL0 register description][control] specifies its disabled
status semantics.

## Budget policy and consequences

`APPLICATION_EXECUTION_BUDGET_US` is trusted kernel policy, provisionally
10 ms per entry. No application argument, grant or service can change it.
Conversion rounds upward using the reported counter frequency. Counter
overflow, a zero/exhausted entry number, missing timer initialization or
masked application IRQs cannot admit an unprotected entry.

The current applications deliberately return through short syscall slices:
the console stages 128 output bytes and reads at most 32 input bytes, while
the diagnostic application performs four explicit syscall entries. There
are no archived target entry-duration measurements establishing a maximum.
The provisional budget therefore requires target calibration before final
acceptance; it is not represented as an empirically proven safe bound.

The operational scale is UART receive buffering: 255 usable ring bytes at
115200 baud with 8N1 occupy about 22.1 ms on the wire. Ten milliseconds
leaves some nominal buffering margin while avoiding a one-millisecond
deadline comparable to the existing foreground idle delay. This is a policy
tradeoff, not a losslessness or MIDI-latency guarantee. Acceptance must
measure ordinary entry maxima under representative input/output and USB/MIDI
activity and confirm substantial margin below the budget. A valid but
long-running computation can be terminated; split application work through
existing syscall returns when appropriate.

The interval includes entry-tail construction and ordinary IRQ time while
the application is entered. It excludes foreground syscall service and
other EL1 hardware work. UART IRQ FIFO draining, PCIe MMIO, masked audits
and other IRQ-disabled execution can delay delivery. The watchdog bounds
neither those operations nor total response latency. Its higher GIC
priority orders pending delivery but does not introduce nested interrupts.

## Entry, disarm and races

Each arming records `(context ID, instance, entry number)`, start counter,
deadline and armed state. The entry number is the nonzero per-instance
resumption number; APPLICATION entries reject exhaustion rather than wrap.

1. Foreground admission verifies the original mappings/backing and IRQ
   eligibility, then selects the existing user root and probes its stack.
   No application timer is armed during those operations.
2. Assembly saves the complete trusted continuation, including original
   DAIF, then masks exceptions before the C entry callback publishes RUNNING,
   its kernel continuation pointer and the incremented entry number.
3. With IRQs masked, arming disables/masks the old source, synchronizes,
   disables and clears PPI pending state, and invalidates old expiry receipt.
   It publishes the new association/deadline before programming CVAL and
   enabling the timer and PPI. ISB/DSB order timer and GIC operations.
4. Assembly copies the user frame to its temporary stack frame. ERET restores
   EL0 PSTATE with IRQs enabled. Expiry during this masked tail becomes an
   IRQ of this entry after ERET, potentially before its first instruction.
5. An owned synchronous return disarms at the synchronous ownership boundary,
   before restoring idle mappings or servicing the syscall. The source is
   disabled/masked before clearing its GIC pending state. A second defensive
   foreground leave is idempotent. Fault, syscall and completion paths all
   invalidate the execution association.

A timer IAR token alone never establishes timeout. The handler also requires
an armed current comparator, enabled/unmasked ISTATUS and the current counter
at or beyond the recorded deadline. An early stale token leaves a fresh EL0
entry's timer running. A disarmed or EL1 notification is quiesced without
redirecting the kernel or terminating an application. An expiry receipt is
consumed only once and must match the actual active context, instance and
entry. Peer, replacement and previous-entry receipts cannot authorize it.

If a synchronous exception is selected before the deadline IRQ, its normal
disarm wins, even if the source becomes pending during synchronous entry.
No pending token is carried unconditionally into the next entry. Ordinary
UART/MSI interrupts preserve the application frame and keep its timer armed.

## Interruption and termination

Timer dispatch quiesces the source before the existing full-token GIC EOI.
It changes no frame, root or lifetime. The IRQ core then invokes a separate
owned interruption operation. This validates the active APPLICATION,
original root, exact execution association and live trusted continuation.

The operation stores the original IRQ frame, including every GPR, PC,
PSTATE and user SP, and records comparator/IRQ timestamps. IRQ ESR/FAR are
not synchronous fault evidence. It marks a transient INTERRUPTED state,
restores idle TTBR0 through the existing checked MMU mechanism, and copies
the separately saved full EL1 continuation into the return frame. TTBR1,
kernel stack, VBAR and the other translation controls remain invariant.
No EL0 value supplies privileged PC, mode, SP or registers.

ERET returns through the existing assembly register/SP/NZCV/DAIF/SP_EL0
checker. The first foreground counter sample is retained before defensive
disarm/root restoration. Current policy then changes INTERRUPTED to EXITED
with `EXECUTION_TIMEOUT`, revoking authority through the same nonblocking
lifetime termination operation as other application deaths. Interruption
itself preserves state separately from this policy; no resumable preemption
is implemented. Liveness and controlled-copy checks reject INTERRUPTED.

Timeout identity, original frame and timing remain until successful reset
or replacement. `el0_context_get_timeout()` copies this evidence;
`el0_context_get_fault()` does not misclassify it as a synchronous fault.
Resource reclamation remains foreground work. Terminal receive-epoch
completion, pending/blocked cleanup and all reset/replacement barriers are
unchanged. Death still establishes no hardware or DMA quiescence.

## IRQ integrity

An armed IRQ observer still requires byte-for-byte frame, MMU and VBAR
preservation across dispatch/EOI, including a timer interrupt. Only after
that check may the owned interruption construct a continuation. The result
is compared against a separate complete expected continuation. The second
MMU check permits exactly the required idle TTBR0 transition, retaining all
other register and VBAR checks. Ordinary IRQs retain full preservation.
Unarmed timeout handling also checks the full expected continuation.

IRQ records retain both interrupted and continuation frames, pre/post MMU
observations and an explicit redirection flag. `irq` reports the distinction.
Mapping inspection verifies the original interrupted code against its
recorded static user root, independently of later reset/reuse. Existing
fatal unowned synchronous exceptions, SError, unexpected IRQ sources and
kernel invariant handling remain fatal.

## Development procedure and timing

`watchdog status` reports frequency, budget ticks, arm/return/expiry/stale
counts and maximum normal-entry/programming/disarming samples. Convert
ticks using `ticks * 1000000 / frequency` with sufficient arithmetic width.
Normal-entry samples run from comparator publication to synchronous disarm
and include entry-tail, IRQ and initial exception-handler work. Programming
and disarming samples cover their hardware operations; they are not a full
syscall/entry overhead benchmark. Counts are observations, not authorization.

the fixed `watchdog` procedure with trusted slot selection requires both slots EMPTY, idle mappings, no execution
or service claim, enabled IRQs, configured timer and KERNEL terminal state.
It first programs a fixed one-millisecond EL1 delivery probe with a 100 ms
polling failure bound. The actual PPI handler must report an enabled expired
comparator without redirecting EL1. Only then does it admit a peer and the
named nontrapping fixture through APPLICATION execution.
The procedure rearms the IRQ observer, replacing its previous samples. Its
USB grant exercises lifetime revocation without changing enumeration policy.

The fixture is immutable code in the existing diagnostic RX page. It sets
all GPRs and NZCV to known values and branches forever without any trap.
Only a named trusted development admission selects it; ordinary application
descriptors, images and entry behavior are unchanged. No arbitrary entry
argument or execute-test IPC is provided. This diagnostic uses the ordinary
production arming, IRQ, continuation and lifetime paths.

The procedure checks actual timeout identity/registers, idle restoration,
the assembly continuation checker, peer evidence/backing preservation,
authority denial and rejection of reset/replacement while a genuine accepted
terminal grant still awaits receive-epoch reclamation. A one-millisecond
post-return sample checks source quiescence. It releases only the test peer,
retaining timeout evidence. The outer loop completes the normal terminal
epoch and recovery guard; the operator explicitly resets afterward.

Reported budget and IRQ interval are counter differences. Deadline-to-IRQ
is lateness to the C handler sample, not direct hardware assertion latency.
IRQ-to-C is the interval from that sample through EOI, root restoration and
the checked assembly continuation to the first foreground counter read.
No numerical target measurements are implied by compilation or host tests.
Run the [target acceptance procedure](testing.md#fixed-failure-and-diagnostic-acceptance)
on both selections. Synthetic handler calls cannot establish involuntary
hardware interruption. Failure of lower-EL delivery can require a manual
reboot; this is not a whole-system watchdog.

[bcm]: https://pip-assets.raspberrypi.com/categories/545-raspberry-pi-4-model-b/documents/RP-008248-DS-1-bcm2711-peripherals.pdf
[timer]: https://developer.arm.com/-/media/Arm%20Developer%20Community/PDF/Learn%20the%20Architecture/Generic%20Timer.pdf?revision=c710e7a7-9f52-4901-8c9d-91b19f44f9c7
[gic]: https://documentation-service.arm.com/static/5f8ff21df86e16515cdbfafe
[control]: https://support.arm.com/documentation/ddi0601/2023-06/AArch64-Registers/CNTP-CTL-EL0--Counter-timer-Physical-Timer-Control-Register
