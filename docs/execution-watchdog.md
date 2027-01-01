# Execution timer, policies and evidence

One owner (`src/execution_watchdog.c`) controls the existing architectural
physical timer. Trusted STAGED preparation selects an exact instance's policy;
launch fixes it. There is no application policy-control ABI.

| Policy | Timer and fatal limit |
| --- | --- |
| ORDINARY | Resumable 1000 us quanta; no cumulative fatal budget. |
| SUPERVISED | Resumable 1000 us quanta; cumulative 10000 us budget between qualifying syscall traps. |
| FATAL DIAGNOSTIC | Existing single-entry 10000 us fatal limit, without ordinary preemption. |

The values are central in `execution_watchdog.h`. Ordinary application creation
selects ORDINARY. Console supervision explicitly selects SUPERVISED, including
its nontrapping recovery fixture. Fixed exclusive application procedures select
FATAL DIAGNOSTIC; architectural DIAGNOSTIC workloads retain their separate
trusted, untimed execution contract.

## Measurement and races

Accounting uses physical-counter ticks, with checked ceiling conversion from
microseconds and checked absolute deadlines. Entry arms while IRQs are masked,
using the smaller of the quantum and remaining fatal budget. FATAL DIAGNOSTIC
starts a fresh per-entry budget. SUPERVISED carries the remaining budget across
all ordinary preemptions. Accumulated ticks and observation counters saturate;
remaining budget subtraction clamps at zero.

The measured interval starts at the counter read immediately before comparator
programming in the entry callback. It ends at the timer driver's counter read
for an accepted IRQ, or at the exact synchronous-return counter sample before
syscall classification/servicing. It includes final timer programming, frame
installation/ERET, exception entry, and interrupt dispatch up to that sample.
Intervening ordinary IRQ handling, delayed timer delivery and independently
armed IRQ-observer work before the timer sample are included. Root selection
and pre-entry probes, forensic work after the stop sample, trusted continuation
restoration, copied syscall servicing, foreground work and other process turns
are excluded. This is an elapsed execution interval with those stated overheads,
not an instruction-level CPU-cycle measurement or the scheduler's complete
dispatch duration. The counter must remain monotonic over each armed interval.

An exact owned AArch64 `SVC #0` trap qualifies, including operations returning
an ABI error; faults and other SVCs do not. The stop sample decides a race:
a sample at or beyond the fatal deadline terminates before syscall servicing
and cannot replenish the budget. Fatal exhaustion wins a coincident quantum.
An exhausted fatal budget also wins over a nonqualifying synchronous trap;
the original architectural cause remains in its retained timeout frame.
A timely qualifying trap replenishes SUPERVISED; a syscall reaching only the
quantum deadline can return normally. A late synchronous timeout retains its
real vector/ESR/PC, with `irq_at=0`, rather than inventing an IRQ.

Voluntary yield (NOP), timed sleep and bounded event waits qualify under this same trap rule.
Time spent BLOCKED consumes no quantum, fatal budget or accumulated execution
ticks. Deadline reconciliation uses monotonic uptime, not the execution counter,
and does not arm the physical timer.

Arming/disarming, one-event consumption and accounting are exact instance/entry
aware. IRQ acceptance still requires a lower-EL frame, enabled/unmasked comparator
condition and elapsed current deadline. Early/stale tokens preserve a fresh
armed timer. EL1-origin notifications produce no application event or charge.
The source is deasserted before GIC EOI; owned redirection follows EOI and any
independently armed IRQ integrity checks. New arming discards stale pending
state, and the process owner validates attribution before charging an event.

## Return and observations

An ordinary expiry copies the full frame and TPIDR_EL0, preserves the interrupted
PC without adjustment, restores idle and the trusted EL1 continuation, then
becomes YIELDED in foreground context. No syscall result, revocation or cleanup
is fabricated. The scheduler advances normally and services subsystems before
the next entry. The supervisor treats this as healthy execution.

Routine preemption collects no full forensic record. Only current resumable
state and bounded accounting persist. Fatal expiry captures/finalizes existing
attributable evidence and uses normal termination/revocation/reclamation.
Independently armed IRQ observations retain their bounded copied records and
integrity checks even for ordinary preemption. Their records remain independent
of subsequently mutable process frames.

`irq` reports frequency, quantum/fatal ticks, preemptions, distinct fatal timeout
counts and maximum preemption stop-sample-to-foreground-return ticks. That last
measurement ends immediately after the assembly continuation checks and excludes
entry, pre-sample IRQ work and later foreground cleanup. `process status SLOT`
reports policy, preemptions, accumulated ticks, remaining fatal budget and timeout
count. Compact timeout observations expose the fatal deadline, stop counter and
actual vector; native retained events also retain the comparator deadline.
Process/IRQ/timeout wire sizes and their clients are updated together. Paged
forensic frame formats are unchanged. Reading evidence after destruction/reuse
never revisits retired mappings.

The timer never preempts EL1, selects another process in IRQ context, or bounds
synchronous driver waits. See [development procedures](development-diagnostics.md)
for the interactive compute demonstration and fatal recovery checks.
