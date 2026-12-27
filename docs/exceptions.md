# Exceptions in the high kernel

VBAR_EL1 permanently names the high-linked, 2048-byte-aligned vector
array. All sixteen slots and their entry stubs execute through TTBR1.
Normal C handler calls are direct branches to high-linked functions;
there are no low target literals or service bridges.

The shared `exception_frame_t` is 304 bytes: x0-x30, interrupted SP,
ELR, SPSR, ESR, FAR, SP_EL0 and vector number. Assembly and C share the
existing offsets. EL1h frames record a high interrupted SP; lower EL
frames record the user SP while their storage and C handler SP are on
the permanently high 16 KiB EL1 stack. No layout changes are needed for
high PCs, LRs or frame pointers: these are full 64-bit saved values.

Assembly restores the trusted frame, ELR_EL1, SPSR_EL1 and SP_EL0 before
ERET. IRQ acknowledgement, dispatch and EOI use the normal IRQ path.
Ordinary IRQ handlers do not switch roots or pump foreground USB/MIDI
services. The owned application deadline path restores idle TTBR0 after
timer dispatch/EOI, separately from unchanged ordinary dispatch. TTBR1 keeps
kernel code/data/stack available under either user root.

## Recovery and containment

The dispatcher implements three ownership contracts:

- EL1 `svc`: exact vector, ESR/immediate, EL1h mode and linked resume
  site. Other EL1 synchronous faults remain fatal.
- Serial `el0`: only the exact diagnostic stage, instruction site,
  EC/status/WnR and valid FAR authorize a memory-fault resume. Unexpected
  faults remain fatal. The absent low kernel-data leaf requires DFSC 7;
  code write and stack execute require permission status 15.
- Cooperative process entry: only a running owned context with a live trusted
  kernel continuation, lower synchronous vector and EL0t may yield,
  suspend a system call, exit or terminate. An unowned exception and
  SError remain fatal. An owned user fault terminates that context;
  it never resumes the faulting instruction. This containment is not kernel
  fault recovery.

On EL0 yield, system call, exit or contained fault, the user frame is
retained, TTBR0 returns to the idle root, and the trusted high kernel frame
is copied into the live exception frame. ERET resumes high EL1 code.
No user value supplies a privileged continuation PC, mode or register.
The temporary kernel-frame pointer is cleared before returning.

An [owned watchdog IRQ](execution-watchdog.md) can also return through this
trusted continuation. It retains its original IRQ frame separately and
does not fabricate synchronous fault evidence. The full continuation is
validated independently; timeout termination policy runs in foreground code.

The cooperative workload's SVC classification is separate from execution
ownership. The mechanism first requires the selected RUNNING context,
live trusted continuation, correct user root, lower synchronous vector
and EL0t; SError is excluded. Exact `svc #0` syndrome suspends a general
system-call request without inspecting a diagnostic PC range. Its handler
executes only through [foreground dispatch](syscalls.md) after the trusted
return and expiration of transition pointers. Diagnostic SVC policy checks
the existing immediate/syndrome and program range or exact diagnostic exit
sites. Diagnostic progress,
register and expected fault-site checks run after the trusted return;
they cannot authorise containment or supply an EL1 continuation.

Fatal diagnostics retain raw vector, ESR, ELR, FAR and SPSR reporting,
including full high addresses. The general EL0 ABI does not provide EL1
fault recovery or change the separate serial/EL1 diagnostic policies.

## Observations

`svc` checks x0-x30, SP, NZCV and DAIF. The same command also
reports the actual high vector instruction and C handler PC, with AT
physical outputs and high stack validation. The vector PC comes from
its executed ADR; it is not inferred from VBAR.

EL0 `irq arm`, with independent IRQ control permission, records at most one
acknowledged real EL1h IRQ and one real EL0 IRQ after deferred claim-
release/idle validation. Spurious sources leave the observer armed. The
recorder checks that dispatch preserves the frame and MMU/VBAR state. This
remains strict for timer dispatch/EOI. A subsequent explicitly owned
watchdog continuation is checked separately and recorded with its original
frame and the intended idle-root transition. Foreground inspection checks
high handler PC/SP translations, known source, completed dispatch/EOI and
the interrupted address. An EL0 record requires an owned user root, valid
code and an aligned SP within the user stack. `NOT OBSERVED` is not PASS.
EL0 IRQ delivery during the very short diagnostic is timing-dependent; no
synthetic IRQ is reported as physical evidence.

The [console diagnostics](testing.md)
describes the IRQ/ERET checks and their expected outcomes.

See [`exceptions.h`](../src/exceptions.h),
[`exception_frame.inc`](../src/exception_frame.inc),
[`exceptions.S`](../src/exceptions.S),
[`exception_dispatch.c`](../src/exception_dispatch.c) and
[`kernel_status.c`](../src/kernel_status.c).

Historical architectural records follow the
[execution evidence contract](execution-evidence.md). Original-space
inspection and exact owner/entry attribution happen before restoration
and ownership loss. Retained reads use copied values, including mapping
outcomes and trusted continuation evidence, without revisiting old user
roots or backing. Invalid user PC/SP validation is evidence, not by itself
a kernel failure. These records never replace live MMU validation or
resource-reclamation barriers.
