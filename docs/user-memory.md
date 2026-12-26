# Controlled user-memory access

Development procedures are selected at build time; the
[fixed catalogue](development-diagnostics.md) defines their execution and
ownership contracts.

Trusted EL1 foreground callers use `user_memory.h` to validate and copy
buffers belonging to one of the two fixed-capacity process records. The public
interface takes a trusted context ID and numeric `vaddr_t`, never a user
C pointer. It returns `bool`: true for success, false for rejection.

```c
bool user_memory_validate(unsigned int id, vaddr_t address, size_t length,
    user_memory_access_t access);
bool user_memory_copy_from(unsigned int id, void *destination,
    vaddr_t source, size_t length);
bool user_memory_copy_to(unsigned int id, vaddr_t destination,
    const void *source, size_t length);
```

`USER_MEMORY_READ` and `USER_MEMORY_WRITE` describe access to the user
buffer. Validation transfers no bytes and returns no backing pointer.
Validation and both copy directions share one authoritative resolver.

## Regions and ownership

| Workload | Private stack | Private data/BSS | Actual constants | Text/other |
| --- | --- | --- | --- | --- |
| DIAGNOSTIC | Read/write | Reject | Reject | Reject |
| APPLICATION | Read/write | Read/write | Read only | Reject |

Stack access retains `[0x800000000, 0x800001000)`. Application private data
admits the complete `[0x800038000, 0x80003c000)` capacity, including BSS
and unused bytes initialised by admission. Addresses come from the existing
layout/image definitions, not a separate copy-module layout. Copies may
span internal boundaries between the four writable pages, but must fit
entirely within one permitted region. The stack remains one 4 KiB page.

Constant reads use the associated image's `constants.start..end`, the actual
content extent. Page-rounded mapping padding and unused immutable capacity
are rejected. Application and diagnostic executable text are deliberately
unsupported buffers despite their readable hardware mappings. The privileged
data template, guard/gaps, physical backing aliases, peer backing, kernel
memory and Device addresses are never admitted.

Common VAs identify regions, not owners. The context owner admits its exact
space association through `el0_context_memory_space()` at the existing
readiness boundary. The resolver uses that description's stack and writable
aliases directly. Slot-based backing accessors are not provided.
Shared constants come from its image's const-qualified high pointer.
The resolver stores readable
backing separately from optional writable backing; constants never yield a
writable pointer, and no const qualification is cast away. Direction,
ownership, identity, region and complete-range checks precede buffer access.

Admission requires a READY, YIELDED or suspended SYSCALL context, no active
context or serial EL0 transition, valid kernel mappings, and the empty idle
TTBR0 root selected. EMPTY, RUNNING, EXITED and FAULTED are rejected, even
though their physical backing remains reserved. An active transition
rejects access to its peer as well as itself. The context owner checks its
original space identity, root, stack VA and both private backing PAs.
Application workloads retain their trusted image association. After the
readiness check, a read-only context snapshot selects workload policy. The
foreground, nonreentrant scope prevents intervening destruction/recreation.
The copy module retains no lifecycle snapshots or independent ownership
flags.

Inside an already fully audited foreground service claim, readiness uses
live hardware/root/registration and instance checks. The context owner
requires a full topology audit again before returning completion or EXIT.
Outside that claim each copy retains the full readiness audit. Sealed tables
cannot be changed through mapping APIs, and no EL0 entry or context mutation
can intervene in a synchronous claim. This scope does not grant a reusable
validation token or permission beyond the existing claim.

The MMU constructs and validates each private RW/XN stack mapping and the
shared RO executable page, seals the table topology and owns activation
state. With idle TTBR0 active, each user space must be SEALED. Page-table
construction APIs reject edits outside BUILDING state. Table/backing
storage remains reserved for the kernel's lifetime; no dynamic mapping or
reassignment is supported. The copy mechanism relies on these immutable
contracts rather than walking tables or running user-translation probes.
The kernel-regime check validates the pinned hardware configuration.

After admission, the resolver obtains the context's trusted higher-half
backing alias and adds a bounded byte offset. It never dereferences the
user VA, interprets it as a PA or kernel pointer, or activates a user root.
TTBR0 and TTBR1 remain unchanged. No exception recovery, allocation,
or scheduler is involved. A [foreground system-call service](syscalls.md)
may use this same API while it owns its request claim; SYSCALL remains
quiescent and its original sealed backing remains owned. RUNNING and
active transitions remain ineligible. [IPC transport](ipc.md) uses this
same API, with empty ranges handled by its own canonical zero-VA convention.
It validates both request and full reply capacity before endpoint dispatch.

## Range and copy contract

The start must lie inside the region and length must be nonzero. Only
then is `length <= exclusive_end - start` tested for that logical region.
This subtraction-based check rejects boundary crossings, wraparound and huge
lengths, including
`SIZE_MAX`, without computing an overflowing end. Conversion to a backing
offset happens only after the complete range and ownership are admitted.
First/last bytes, exact pages and unaligned byte ranges are supported.
Transfers cannot cross logical region boundaries, even if both regions
would individually admit the requested direction. Constant reads cannot
extend into mapped padding. There is no scatter/gather fallback.

All other regions are rejected, including shared user code, own and peer
physical aliases, kernel virtual/physical addresses, Device windows and
unmapped addresses. Rejecting the executable page here does not mean EL0
cannot read or execute it. This is a single-region buffer API, not general
user-address-space access. Invalid IDs and access enum values also fail.

Copies reject NULL kernel buffers. Trusted callers must supply a valid
kernel buffer of sufficient length, nonoverlapping with the selected user
backing, as required by the existing `memcpy`. There is no arbitrary
kernel-pointer validator. Callers must honour foreground-only execution;
the API is neither reentrant nor an interrupt-time facility.

Every applicable check precedes access to either buffer. A rejected call
copies nothing and preserves the destination, all private backing,
lifecycle, saved frames and translation roots. A successful call copies
exactly the requested bytes and preserves surrounding destination bytes.
Validation is an observation, not a durable capability: copies revalidate.
The trusted caller must not destroy/recreate a process between operations while
assuming its former identity remains live. Context instance IDs are
observations, not durable user-memory handles.

## Console diagnostic

The fixed `user-copy` procedure requires both slots EMPTY and valid idle
mappings. It inspects stack transfer bounds and rejection behavior using
fixed diagnostic contexts, and private data/BSS/constants in READY
application instances. It compares caller and peer backing around transfers
and never resumes an overwritten stack. It does not depend on private
application symbols or execute application-specific lifecycle sequences.

Application checks fill and compare all four writable pages, read/write
across each internal page boundary and reject region crossings and aliases
on every backing page. Poisoned storage is scrubbed across complete extents
on diagnostic/application reuse; occupied admission rejection preserves
both contexts, saved frames and backing. Constant buffers cover the full
32 KiB capacity without large automatic stack allocations.

The fixed procedure releases only its own claims and explicitly terminates,
reclaims and destroys its processes. It does not provide arbitrary memory
access through the console. Use [context inspection](el0-contexts.md) and
the [build guide](testing.md) for normal application entry and status
observations.
