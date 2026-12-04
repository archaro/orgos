# Trusted application admission

`el0_context_start_application(id)` admits the sole embedded static image
into either of the two existing slots. It accepts no image, entry, stack
or backing argument. `el0_context_start(id, initial)` remains the trusted
diagnostic-frame interface with its original diagnostic-page PC and stack
restrictions. Both use one admission mechanism and the existing lifecycle,
assembly transition, roots and syscall dispatcher.

## Identity and transaction boundary

The mechanism records NONE, DIAGNOSTIC or APPLICATION in read-only info
snapshots. NONE belongs to an EMPTY reset slot. Workload identity persists
through the instance's lifecycle and never comes from its current user PC.
The private slot also pins the trusted image pointer for APPLICATION, with
NULL for DIAGNOSTIC. Both stack and data physical backing are bound to the
context's static root and checked before resume and controlled-copy access.
The entry callback validates the association again under the selected root.

Admission requires EMPTY or EXITED, an available nonzero instance number,
no active transition or foreground service claim, no conflicting serial
EL0 execution, healthy sealed mappings and idle TTBR0. Complete backing
extents and the application descriptor/entry mapping are validated before
any persistent slot or private-memory write. The existing exact MMU audit
checks the entire root topology against the embedded image and static
backing. Entry inspection additionally checks its intended physical RX leaf.

Diagnostic input frames are copied locally before scrubbing, including when
the trusted input aliases old private backing. Application frames are built
locally from trusted metadata. Rejection changes neither slot, saved frame,
fault evidence, private pages, peer nor instance counter. After the first
scrub write, all remaining work is deterministic and non-failing. READY is
published only after memory and frame preparation.

## Initial state and memory

The initial application frame has descriptor entry PC, SP and SP_EL0 at the
exclusive stack top, sixteen-byte stack alignment, EL0t, zero GPRs including
LR, and zero NZCV. The first transition inherits DAIF from the trusted EL1
continuation in the existing way. Zero LR does not supply termination.

Application admission clears the complete private data and stack pages,
then copies exactly the initialised-data template to its writable-region
offset through trusted high aliases. Descriptor, source, destination,
capacity and BSS relationships are validated first. BSS, alignment gaps and
unused writable capacity remain zero. No user VA is dereferenced at EL1.

Diagnostic admission continues to clear both pages without copying the
template. Serial `el0` retains its context-0 ownership exclusion and scrub
rules. Reset discards identity, image association, frame and fault state;
it need not erase backing immediately. Every subsequent successful start
scrubs all private user-accessible backing before READY.

Text and constants remain immutable firmware-loaded storage. Admission
changes no tables and needs no new TLB or instruction-cache maintenance.
The existing five-page roots, permissions, static reservations and 4 KiB
stack capacity remain unchanged.

## Exceptions, copies and IRQ observations

General `svc #0` is available to both workload types through the existing
owned trap, foreground service claim and dispatcher. Legacy yield/exit
classification requires DIAGNOSTIC identity before applying all existing
syndrome, range and exact-site restrictions. An application cannot acquire
legacy SVC authority by branching into shared diagnostic instructions;
an unadmitted legacy SVC follows ordinary owned fault containment.

This is software admission policy. Both executable regions remain mapped
in each root, so identity is not hardware isolation between those regions.

Controlled copies retain READY/YIELDED/SYSCALL ownership and idle TTBR0
requirements. Applications admit their stack and full private writable
capacity in both directions, plus actual constant content for reads only.
Diagnostics remain stack-only; text, padding and template aliases reject.
See [controlled memory](user-memory.md). IPC/syscall handlers continue to use
the same copy API.

IRQ verification recognises the diagnostic page or actual application
executable content, excluding application page padding/capacity. It checks
the intended PA, page descriptor, RO access, AF, PXN, executable UXN state,
WB/shareability and the established processor/vector/stack/dispatch state.
Retrospective verification walks the recorded TTBR0's static root rather
than consulting a current workload. The immutable image and sealed roots
outlive reset/reuse; no live workload identity is needed for this mapping
observation. A diagnostic-region IRQ PC grants no legacy SVC authority.

## Focused admission diagnostic

```text
el0ctx application test 0
el0ctx application test 1
```

Each command requires both slots EMPTY and healthy idle mappings. It owns
its new instances, verifies both full private pages and saved state, runs
the selected application through its existing NOP suspension, then resets
only its own instances. It never resumes the following sentinel BRK.
The other slot is an independently admitted READY peer whose state/backing
is compared around admission, execution, rejection and reuse. Before the
claim test it is reset, so blocked admission targets a genuinely available
EMPTY peer; it is admitted again for the production-dispatch smoke.

Coverage includes deterministic initial state, exact template restoration,
zero BSS/unused capacity/stack, invalid IDs, diagnostic-API application-PC
rejection, owned/FAULTED admission rejection, service-claim exclusion,
workload-specific copies, serial ownership, reset/restart,
application-to-diagnostic reuse and direct EXITED-diagnostic-to-application
reuse. Rejected operations
compare complete frame/info and both private pages for both contexts.

The diagnostic first captures a real NOP using raw resume, inspects its
request and tests a foreground claim, then completes that claim explicitly.
A fresh application instance separately uses `syscall_resume()` for normal
production dispatch and completion. Each NOP completes to YIELDED with no
legacy yield count or application exit; the test explicitly resets it.

Legacy-site classification tests are synthetic frames carrying an actual
APPLICATION identity. They are not execution of a cross-region branch.
Active-transition and immutable-descriptor corruption cases are not injected
on the Pi. Host tests exercise production C admission/policy/dispatch with
synthetic MMU/traps, including exhaustion, rejected environments, bad entry
permissions/PA, corrupted ownership and application-padding rejection.

Expected output is `Application admission context ID: PASS` with zero
failures, both slots EMPTY and the idle higher-half regime restored. A
passing target build or host fixture does not establish successful EL0
execution; that requires running the commands on the Pi.

The application can now run through trusted admission, but there is no
reusable userspace runtime, scheduler or console service. Normal
[application termination](application-termination.md) uses the same owner;
direct restart from EXITED clears completion observations and restores
the original deterministic frame and private memory.
The separate [execution diagnostic](application-execution.md) verifies C
persistence, genuine application IPC and actual protection faults. Kernel
mechanism code does not inspect application C symbols or calculation results.

## Generic image diagnostics

Descriptor and admission validity do not depend on acceptance symbol names
or workload behaviour. `el0ctx application test ID` always verifies generic
READY admission, exact frame, full private scrub, optional template restore,
rejection preservation and diagnostic reuse. For an empty template the
payload-end pointer is only a zero-length marker; production admission
skips conversion and copying. Logical empty BSS does not shrink the writable
page or its copy eligibility.

Only the explicit acceptance diagnostic contract adds raw application entry,
known NOP capture/claim/completion and the NOP dispatch sequence. Without it,
the command reports `Application admission generic context ID: PASS` plus
UNAVAILABLE for acceptance execution. Unknown ordinary applications are not
resumed by generic admission checks. Normal acceptance firmware retains the
existing full admission result and assertions.
