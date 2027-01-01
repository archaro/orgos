# Process ownership and execution

`src/process_limits.h` configures a bounded process pool, normally four.
Every admitted process owns one allocator-backed address space and a saved
exception frame. Image catalogue capacity and domain resource pools have
independent bounds. No slot has inherent image identity or authority.

## Creation and mappings

Trusted code selects a canonical catalogue entry and calls
`el0_context_create_application`. Creation targets an EMPTY slot, prepares
private storage and frame, registers a validated hierarchy and attaches its
factory owner before publishing a live STAGED application. Failures leave
output unchanged and roll back proven acquisitions. An invariant failure retains quarantined
storage rather than falsely reporting an EMPTY reusable owner.

A process retains exact `{slot, instance}` identity. Factory references use
a separate generation, and scoped unattached borrows use another token.
Nonzero identities never wrap into reuse. Capture an exact reference once
for a delayed trusted action; do not recapture a slot to authorize it.

Each ordinary process allocates ten pages: four writable, one stack and
five tables. Initialized data is copied from the image template, with BSS,
unused writable storage and stack cleared. The factory's acquisition ledger
is the authority for physical ownership. Public descriptions and retained
observations are not allocation capabilities.

## Launch and foreground scheduling

`el0_context_launch(process)` changes an exact live ordinary APPLICATION from
STAGED to READY. It validates factory ownership, private mappings, initial
frame, idle root, watchdog/IRQ prerequisites and absence of transitions,
claims or scoped factory borrows. It executes no instruction, changes no
frame/private memory, allocates nothing and grants no authority. Duplicate,
stale, terminated or diagnostic-workload launches reject. Grant and terminal
requirements belong to the caller's policy, not this mechanism.

`syscall_resume(process)` enters an eligible exact process and dispatches
its applicable copied syscall after return. Root selection checks the
process/factory association and hardware root. Stack probes verify the real
owner and occupied peers. Saved x0-x30, SP and PSTATE are independent for
each instance. The trusted EL1 continuation belongs only to the current
entry and expires before syscall servicing.

STAGED, READY/YIELDED, RUNNING, pending SYSCALL, BLOCKED, EXITED/FAULTED and quarantined states
are distinct. A retained syscall claim prevents conflicting entry or
management. The context owner preserves original trap/watchdog evidence and
restores the idle kernel root before ordinary foreground policy resumes.
Creation and execution require the established quiescent/idle contracts.

STAGED owns its factory space and may receive trusted administrative grants
and terminal handover through `el0_context_preparation_ready`. It cannot
resume, select an execution root or acquire a syscall claim. Foreground
user-memory copies intentionally remain unavailable until READY; trusted
inspection/initialization uses scoped authoritative space views. Launch
does not repeat factory initialization. `el0_context_owned_live` validates
live exact ownership/topology independently of copy or execution readiness;
temporary copy ineligibility does not revoke grants. Invalid ownership or
owned topology fails closed.

The independently linked diagnostic C image is an ordinary APPLICATION and
requires launch, including in development firmware. Dedicated architectural
DIAGNOSTIC workloads instead use trusted frames and zero-data creation,
publish READY directly and cannot use application launch or administrative
grants. Their fixed explicit execution contract is unchanged.

Independent live instance-bound grants control terminal use, observation,
USB/MIDI policy and provisioning, USB hardware requests, MSI, IRQ and audit
control. Image selection or slot selection supplies none of those grants.
Ordinary console commands observe processes; they do not launch or control
other processes. `application list`, `application status NAME`,
`process list` and `process status SLOT` expose copied current observations.
STAGED uses explicit wire value 9 and BLOCKED value 10; earlier state encodings
are unchanged. Process observations include wait kind (0 none, 1 sleep, 2 event),
selected condition flags, optional absolute uptime deadline and a saturating
per-instance actual block count. `process status SLOT` shows these fields.
During self-observation the console is servicing its request, so active wait
fields are normally zero; a nonzero/increasing block count confirms prior blocking.
The bounded 256-byte process reply packs kind/flags into the low/high 32 bits at
offset 232, deadline at 240 and block count at 248. Native/client fields are explicit.

## Claim-free bounded waits

A future SLEEP_UNTIL publishes BLOCKED under the actual synchronous claim,
then releases that claim. The existing private process record retains only a
wait kind, selections, optional deadline, original MIDI resource ID, terminal
epoch and non-wrapping per-instance wait serial alongside its
saved architectural continuation. It retains no application pointer, IPC buffer,
exception-stack pointer or suspended kernel stack. BLOCKED is healthy live
ownership: terminal, grants, USB requests and MIDI resources remain associated.
It is excluded from execution-space selection and ordinary user-copy admission.

WAIT uses the same machinery for terminal input, one exact MIDI IN resource
and an optional deadline. It checks predicates before blocking and again after
publication/claim release. UART IRQ publication between those checks cannot be
lost: the software-ring level stays ready until the ordinary consumer reads it.
Only foreground code changes process state. Terminal association/epoch and MIDI
resource/native-open identity remain exact across claim-free observations.

Before normal scheduler selection, a bounded foreground scan reconciles every
actionable waiter. It defers under conflicting claims/transitions/borrows and checks
idle mappings, exact process/space identity and the active wait identity.
Private completion changes only x0/x1 (WAIT's result mask or sleep's zero), clears the active wait and publishes
YIELDED; PC, SP, x2-x30, PSTATE and TPIDR_EL0 remain intact. No claim or entry
is fabricated. Ordinary scheduling selects the resumed process. Trusted
termination invalidates its wait before revocation and normal reclamation;
old waits cannot act on later waits or replacement instances.

## Reusing the interfaces

The native management interface is in [el0_context.h](../src/el0_context.h).
Factory ownership is in [user_space_factory.h](../src/user_space_factory.h),
with private attachment in [process_space.h](../src/process_space.h).
Descriptors borrowed from those owners are scoped trusted views, not
mutable frames or application authority.

Termination, resource reconciliation and destruction are separate operations;
see [instance lifetime](instance-lifetime.md). Consumers must preserve exact
identity, finalized evidence, claim exclusion and release gates. The current
implementation is serial and foreground-only; these interfaces are not reentrant.

## Selection and turns

The normal foreground coordinator calls `scheduler_step()` once after USB/MIDI,
reclamation, deferred control and console supervision. A circular scan of
`PROCESS_CAPACITY` selects one ordinary launched APPLICATION in READY/YIELDED,
captures its exact reference, advances the cursor and calls `syscall_resume()`
once. Every syscall ends the turn, including completed synchronous copied IPC.
Subsystem servicing occurs before the next selection. Stable continuously
runnable populations receive one opportunity per rotation, without priorities
or equal-time guarantees. Ordinary timer quanta return the exact saved frame
to YIELDED, without fabricated syscall completion or resource revocation.
[Execution policy](execution-watchdog.md) distinguishes ordinary computation,
cumulatively supervised execution and single-entry fatal diagnostics.

The scheduler stores only its cursor. Process/factory metadata supplies a
lightweight eligibility/association check; the existing entry boundary retains
the full ownership, mapping and stack audits. STAGED, terminated, quarantined,
pending-syscall, BLOCKED and architectural DIAGNOSTIC contexts are skipped. Global
claims, scoped borrows or unavailable IRQ/execution-timer prerequisites defer selection.
No entry occurs from IRQs or recursive foreground servicing.

Results distinguish idle, deferred, dispatched, process failure and kernel
invariant failure. An invalid/refused candidate consumes its opportunity and
is terminated by exact reference, retaining its record/resources for normal
reclamation. A leaked claim, wrong idle root or changed identity is a kernel
failure and halts normal dispatch. Results identify actual entries and their
start/end times; refusal supplies no execution interval. The console supervisor
observes its exact result immediately after dispatch, without owning selection.

Normal dispatch is disabled for fixed non-console development procedures,
including after they finish: their deliberately retained intermediate states
remain under exclusive trusted control. Console procedures use normal scheduling.
Idle pacing depends on dispatch results and known immediate foreground work,
rather than terminal ownership. No delay is imposed after an execution or
failed selection; when USB notification/catch-up, deferred control and
supervision have no work, idle delay is capped by the earlier of one millisecond
and the nearest selected wait deadline. Indefinite waits add no deadline; observed
ready input/failure skips idle delay. A fresh uptime sample avoids delaying an
already due wait. There is no new interrupt/timer owner or WFI idle path.

## Architectural execution contract (Cortex-A72)

Each instance privately owns an opaque 64-bit `TPIDR_EL0`, initialized to
zero at creation, captured on syscall/yield, exit, fault and watchdog return,
and restored at entry. Destruction clears it; slot reuse cannot inherit it.
It grants no authority and defines no TLS ABI. `TPIDRRO_EL0` is fixed zero.
Kernel C always runs with `TPIDR_EL0=0`; user values are never dereferenced.

Lower-EL vectors save TP in a private aligned 16-byte stack sidecar before
clearing the register for C. Ordinary IRQs and intermediate serial diagnostic
traps restore that interrupted value; an owned return to the trusted EL1
continuation installs zero. Explicit process entry loads its private value
with exceptions masked, after C and before ERET. The serial development
launcher starts at zero. The shared exception frame remains 304 bytes;
retained evidence and public observation formats are unchanged.

Boot establishes the following controls on both EL2 and direct-EL1 paths,
before the MMU records its pinned SCTLR value:

| Control | Application policy |
| --- | --- |
| CPACR_EL1.FPEN=00 | FP/SIMD instructions, register transfers and FPCR/FPSR trap; EL1 also has no FP owner. Compiler flags remain `-mgeneral-regs-only`. |
| SCTLR_EL1.UMA=0 | EL0 DAIF reads/writes and DAIFSet/DAIFClr trap. |
| CNTKCTL_EL1=0 | Counters, counter frequency and physical/virtual timer registers trap; counter event stream disabled. EL1 physical watchdog access is retained. |
| PMUSERENR_EL0=0 | EL0 PMU register/counter access denied. No PMU ownership is exposed. |
| MDSCR_EL1.TDCC=1, MDE/KDE/SS=0 | EL0 debug communication traps; inherited monitor debugging/stepping disabled after OS-lock unlock. Debug control uses read-modify-write. |
| SCTLR_EL1.UCI/UCT/DZE=0 | EL0 cache maintenance, CTR reads and DC ZVA denied. DCZID remains a harmless read-only description. |
| SCTLR_EL1.nTWI/nTWE=0, E0E=0 | Enable traps for waits where architecturally applicable; application data is little-endian. |
| SCTLR_EL1.A/SA0=0, EE=0 | Retain normal-memory unaligned access and little-endian kernel data across both entry paths; initial SP remains validated/aligned. |

Integer registers, NZCV and ordinary barriers/hints remain available. WFI/WFE
can complete without trapping architecturally; they supply no kernel wait or
wakeup service. SEV/SEVL confer no ownership. Privileged system registers,
debug configuration and device/debug memory remain inaccessible to EL0.
TPIDR_EL1 and kernel control registers are trusted kernel state, not application
context. Cortex-A72 has no SVE/SME, pointer authentication or MTE state to save.
FP/SIMD state stays inaccessible rather than being initialized or switched.

Every transition to another context uses ERET, which clears the local
exclusive monitor on Armv8. Reservations cannot pass to another process;
an interrupted exclusive sequence must retry with a fresh load-exclusive.
The fixed process payload verifies both invalidation and successful retries.

The EL2 path sets HCR.RW with virtualization/routing traps off, permits EL1
physical timer/counter access, clears the virtual counter offset, initializes
CPTR_EL2 with the A72 required RES1 bits (`0x33ff`), and leaves PMU/debug
handling at EL1 using MDCR_EL2.HPMN=PMCR.N with other fields zero.
Direct EL1 never accesses EL2 registers. Firmware must already permit AArch64
EL1 system-register, PMU/debug and physical timer access, route interrupts
and application traps to EL1, and leave stage-2 translation disabled. EL3
controls and, for direct EL1, EL2 controls are inaccessible assumptions, not
validated state. External invasive debug authorization remains a platform
firmware/security responsibility. Existing physical-entry MMU/cache and FDT
requirements still apply.

References: [Cortex-A72 TRM](https://documentation-service.arm.com/static/60368ce38f952d2e4134dc2e),
sections 4.3.30/32/34/35, chapters 9/11/12;
Arm's [system-register definitions](https://developer.arm.com/documentation/ddi0601/latest),
particularly TPIDR_EL0, TPIDRRO_EL0, CNTKCTL_EL1, PMUSERENR_EL0 and MDSCR_EL1;
and [Armv8 context-switch support](https://support.arm.com/documentation/ddi0487/mb/-Part-B-The-AArch64-Application-Level-Architecture/-Chapter-B2-The-AArch64-Application-Level-Memory-Model/-B2-12-Synchronization-and-semaphores/-B2-12-4-Context-switch-support).
