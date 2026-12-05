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
buffer. Validation transfers no bytes and returns no backing pointer.
Validation and both copy directions share one authoritative resolver.

## Regions and ownership

| Workload | Private stack | Private data/BSS | Actual constants | Text/other |
| --- | --- | --- | --- | --- |
| DIAGNOSTIC | Read/write | Reject | Reject | Reject |
| APPLICATION | Read/write | Read/write | Read only | Reject |

Stack access retains `[0x800000000, 0x800001000)`. Application private data
admits the complete `[0x800015000, 0x800016000)` capacity, including BSS
and unused bytes initialised by admission. Addresses come from the existing
layout/image definitions, not a separate copy-module layout.

Constant reads use `application_image.constants.start..end`, the actual
content extent. Page-rounded mapping padding and unused immutable capacity
are rejected. Application and diagnostic executable text are deliberately
unsupported buffers despite their readable hardware mappings. The privileged
data template, guard/gaps, physical backing aliases, peer backing, kernel
memory and Device addresses are never admitted.

Common VAs identify regions, not owners. Context IDs select distinct static
private backing through existing accessors. Shared constants come from the
trusted image's const-qualified high pointer. The resolver stores readable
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
foreground, nonreentrant scope prevents intervening reset/reuse. The copy
module retains no lifecycle snapshots or independent ownership flags.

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

## Application diagnostic coverage

`usermem test` retains all diagnostic-workload cases and adds application
READY, suspended SYSCALL (including a held service claim) and YIELDED
transfers for both slots. It verifies restored data and zero BSS, full
private capacity, distinct patterns at identical VAs, actual constants,
first/last bytes, exact-end multi-byte transfers and guarded partial writes.
Every rejection compares caller and peer stack/data pages, saved frames,
lifecycle and roots; copy-from also checks the entire destination sentinel.
The rejection matrix includes constant writes, both executable regions,
constant padding, region/gap/guard crossings, physical/high aliases,
privileged template/kernel/Device addresses, zero lengths and overflow.

A separate pristine application is deliberately resumed into its existing
sentinel BRK to establish FAULTED rejection. No overwritten stack is resumed.
Reset/restart restores the template; reuse as DIAGNOSTIC scrubs the data
page and loses application copy authority while the peer remains unchanged.
The command starts only when both slots are EMPTY, owns every subsequent
instance, releases only its own claims and cleans up its owned slots.

The native `tests/user_memory_test.py` fixture exercises production copies
and IPC with simulated MMU/traps, including invalid environments, identity,
backing and lifecycle guard inputs. These are synthetic host results, not
on-device transition/fault or physical memory evidence.

## Application IPC buffers

The existing IPC transport can read actual application constants or private
data and publish replies into private data or stack. It uses this same API
and retains full advertised-capacity validation before dispatch, complete
request staging, overlap semantics and reply publication only on success.
Diagnostic IPC clients remain stack-only. `ipc test` adds application-buffer
transport cases under genuine application NOP service claims, with synthetic
EL1 arguments; these do not claim application-originated IPC or resumed
application reply consumption. See [IPC](ipc.md).

No general address-space walker, dynamic registration, allocation, user VA
pointer conversion or exception-based copy recovery is introduced. Runtime
and console services remain separate. The
[execution diagnostic](application-execution.md) adds actual application IPC
and protection instructions without changing this copy contract.

## Empty regions and diagnostic selection

Logical constants may be empty while retaining one mapped RO/XN page. In
that case no byte in that backing is a valid controlled-copy buffer, in
either direction. An empty initialized template or logical BSS contributes
no positive logical-region copy case; full private writable and stack page
checks still apply. Template comparisons and restoration copies are skipped
when the template size is zero.

The normal acceptance contract retains all existing application SYSCALL,
YIELDED and sentinel-FAULTED tests and genuine NOP IPC claims. A generic
build keeps application READY/reuse checks and all independent diagnostic
workload tests, without entering the unknown ordinary application.
`usermem test` and `ipc test` then label their aggregate coverage `generic`
and explicitly report acceptance-dependent cases UNAVAILABLE. IPC client
integration remains independent. Production copy and IPC policy is shared
between both builds and unchanged by diagnostic selection.
