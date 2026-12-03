# Controlled user-memory access

Trusted EL1 foreground callers use `user_memory.h` to validate and copy
buffers belonging to one of the two static execution contexts. The public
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
buffer. Both are admitted for the private stack. Validation transfers no
bytes and returns no backing pointer. Copies share the same internal
resolver, so they enforce the same range and ownership rules.

## Region and ownership

The only admitted buffer region is `[0x800000000, 0x800001000)`, exactly
4096 bytes. The common VA identifies a region, not its owner. Context IDs
0 and 1 select different reserved backing pages through `el0_stack.c`.
No physical-address definition is duplicated in the copy mechanism.

Admission requires a READY, YIELDED or suspended SYSCALL context, no active
context or serial EL0 transition, valid kernel mappings, and the empty idle
TTBR0 root selected. EMPTY, RUNNING, EXITED and FAULTED are rejected, even
though their physical backing remains reserved. An active transition
rejects access to its peer as well as itself. The context owner checks its
original space identity, root, stack VA and both private backing PAs.
Application workloads also retain their trusted image association; their
stack buffers use these same rules, without admitting additional regions. The memory
module does not retain lifecycle snapshots or independent ownership flags.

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
scheduler is involved. A [foreground system-call service](syscalls.md)
may use this same API while it owns its request claim; SYSCALL remains
quiescent and its original sealed backing remains owned. RUNNING and
active transitions remain ineligible. [IPC transport](ipc.md) uses this
same API, with empty ranges handled by its own canonical zero-VA convention.
It validates both request and full reply capacity before endpoint dispatch.

## Range and copy contract

The start must lie inside the region and length must be nonzero. Only
then is `length <= exclusive_end - start` tested. This subtraction-based
check rejects boundary crossings, wraparound and huge lengths, including
`SIZE_MAX`, without computing an overflowing end. Conversion to a backing
offset happens only after the complete range and ownership are admitted.
First/last bytes, exact pages and unaligned byte ranges are supported.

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
copies nothing and preserves the destination, both backing pages,
lifecycle, saved frames and translation roots. A successful call copies
exactly the requested bytes and preserves surrounding destination bytes.
Validation is an observation, not a durable capability: copies revalidate.
The trusted caller must not reset/reuse a context between operations while
assuming its former identity remains live. Context instance IDs are
observations, not durable user-memory handles.

## Fixed diagnostic

`usermem test` requires both slots EMPTY and valid idle mappings. It
refuses every non-EMPTY slot, including SYSCALL, without discarding its
state. Explicitly reset workloads only when their results are no longer
needed. There is no arbitrary console memory read/write command.

The test owns both admitted contexts and uses the public API for all
positive transfers and rejection attempts. Fixed high backing reads are
only test oracles, including for lifecycle states the API must reject.
It checks distinct deterministic pages at identical VAs, whole-page and
first/last-byte copies, unaligned 13-byte copies, surrounding guards and
both directions against READY and YIELDED contexts. The rejection matrix
covers range edges, oversized/overflowing ranges, invalid IDs/directions,
NULL buffers, other mappings and aliases. Sentinels, byte-for-byte backing
comparisons, saved-frame/lifecycle comparisons and register snapshots
check preservation. EMPTY, EXITED, FAULTED and reset/reuse are exercised.
Both slots also check
that generic reuse cannot inherit a completed calculation verdict, that
diagnostic resume refuses that workload without mutation, and that reset
and fresh diagnostic start establish the correct instance association.

The test resets and starts intact payloads before producing each lifecycle
state. A payload whose stack was overwritten is never resumed. All owned
slots are reset on normal completion and failure paths. Aggregate failures
remain failures even if cleanup succeeds; unexpected root changes are
reported before attempting idle-root recovery.

The fixed synchronous foreground execution cannot safely invoke this API
while a context is RUNNING or a transition is active. Those rejection
guards are source-inspected, explicitly labelled in test output and not
claimed as dynamic coverage. No exception-handler test hook is installed.
The command reports aggregate `User-memory test: PASS` or `FAIL`, assertion
counts and specific failed phase/context/operation and rejection case.
These are synthetic on-device results, separate from build validation or
physical USB-MIDI delivery. See the
[Pi acceptance commands](higher-half-testing.md#controlled-user-memory).

## Application buffers

EL0 can read its shared executable page, but this API deliberately does
not admit that page as a buffer. An IPC request sourced from read-only
constants must first be copied into the caller's private writable page.
Diagnostic buffers still use that single 4 KiB stack extent. Embedded
application text/constants and private data are now hardware-mapped, but
this API rejects all of them. Admitting additional regions requires an
explicit memory-interface change;
readable EL0 mappings alone do not establish user-copy admission.
