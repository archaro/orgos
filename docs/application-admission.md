# Trusted application admission

`el0_context_start_application(expected, created)` admits the sole embedded
static image
into either of the two existing slots. It accepts no image, entry, stack
or backing argument. `el0_context_start(expected, initial, created)`
remains the trusted
diagnostic-frame interface with its original diagnostic-page PC and stack
restrictions. Both use one admission mechanism and the existing lifecycle,
assembly transition, roots and syscall dispatcher.

`expected` is a kernel-private process reference. Instance zero requires
the selected slot to be EMPTY; a nonzero instance must match the retained
old association before any reuse check or side effect. Fully reclaimed
EXITED replacement therefore names the expected old process explicitly.
On success, optional `created` receives the fresh exact reference. Rejection
preserves that output as well as all existing process state. The reference
does not grant authority.

## Identity and transaction boundary

The mechanism records NONE, DIAGNOSTIC or APPLICATION in read-only info
snapshots. NONE belongs to an EMPTY reset slot. Workload identity persists
through the instance's lifecycle and never comes from its current user PC.
The private slot pins its authoritative per-space description. That object
binds the selected image, static root, registered tables and private stack
and writable backing. Diagnostic workloads retain their own workload
authority despite the application content mapped in the same space.
Backing is checked before resume and controlled-copy access; the entry
callback validates the association again under the selected root. No
separate mutable image association is stored in the context.

Admission requires EMPTY or fully reclaimed EXITED, a nonzero instance number,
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

The authoritative start path also checks the [resource reclamation
barrier](instance-lifetime.md), before any revocation or backing write.
Pending or blocked cleanup rejects direct replacement as well as explicit
reset. Failed admission never terminates a live application or publishes
new authority. Successful replacement cannot inherit the old grants.

## Initial state and memory

The initial application frame has descriptor entry PC, SP and SP_EL0 at the
exclusive stack top, sixteen-byte stack alignment, EL0t, zero GPRs including
LR, and zero NZCV. The first transition inherits DAIF from the trusted EL1
continuation in the existing way. Zero LR does not supply termination.

Application admission clears all four private data pages and the stack page,
then copies exactly the initialised-data template to its writable-region
offset through trusted high aliases. Descriptor, source, destination,
capacity and BSS relationships are validated first. BSS, alignment gaps and
unused writable capacity remain zero. No user VA is dereferenced at EL1.

Diagnostic admission clears the same complete extents without copying the
template. Serial `el0` retains its context-0 ownership exclusion and scrub
rules. Reset discards identity, image association, frame and fault state;
it need not erase backing immediately. Every subsequent successful start
scrubs all private user-accessible backing before READY.

Text and constants remain immutable firmware-loaded storage. Admission
changes no tables and needs no new TLB or instruction-cache maintenance.
Each context retains its five-page root and 4 KiB stack. Its contiguous
private writable reservation is 16 KiB. Admission checks complete backing
extents and stack/data non-overlap before writing any byte.

## Exceptions, copies and IRQ observations

General `svc #0` is available to both workload types through the existing
owned trap, foreground service claim and dispatcher. Diagnostic yield/exit
classification requires DIAGNOSTIC identity before applying all existing
syndrome, range and exact-site restrictions. An application cannot acquire
diagnostic SVC authority by branching into shared diagnostic instructions;
an unadmitted diagnostic SVC follows ordinary owned fault containment.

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
observation. A diagnostic-region IRQ PC grants no diagnostic SVC authority.

## Console inspection

EL0 `el0ctx status [0|1]` reports identity, state and completion; raw roots
and architectural evidence require low-level observation authority.
Automatic supervision calls native admission/reset only after authoritative
cleanup and retains previous evidence before reset. Fixed `contexts`,
`syscall`, `ipc-integration` and watchdog procedures exercise trusted
execution under their declared preconditions. No UART command admits,
steps or resets a context; there is no general executable loader.
