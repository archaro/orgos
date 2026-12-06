# Independent C execution acceptance

`el0ctx application execution` tests the independently linked GNU17
application through the existing image-aware admission, owned EL0 traps,
foreground syscall dispatch, copied IPC and fault-containment paths. It
requires both static slots EMPTY and valid idle mappings, owns only the
instances it admits, and explicitly resets them on completion or failure.
It adds no production process, runtime, syscall or endpoint interface.

## Private control and observation

The entry still calls `acceptance_run()`, then issues a zero-argument NOP
and leaves a sentinel BRK. Zero-initialised mode preserves this default for
existing admission, copy and IPC diagnostics. The calculation reads actual
constants `{6, 7}`, uses a non-inlined multiplication function and volatile
automatic storage, observes initial globals 5 and 0, records result 47 and
increments the initialised global to 6.

Only the trusted execution verifier writes a nonzero mode through
`user_memory_copy_to()` before first execution. The private
`userspace/applications/acceptance/acceptance.h` record contains mode,
negative target, phase,
failures, verified bits, initial observations, result, live stack-buffer VA,
writable end and a 64-byte global buffer. This is a diagnostic protocol,
not an application startup ABI. Admission still accepts only the fixed
image entry and zero initial registers.

The checker derives the control, constants, individual globals and exact
instruction-site addresses from the independent ELF. It validates symbol
type, size, alignment, section identity and containment in actual content.
Diagnostic addresses are emitted separately as
`obj/acceptance/userspace/application.acceptance.h`, with their own JSON
metadata;
the generic image descriptor is unchanged. The verifier uses individual
symbols and `offsetof` within the shared record, never declaration ordering.
Normal result inspection uses controlled copies. Ineligible fault evidence
and immutable/private page comparisons use trusted diagnostic oracles.

| Mode | Bounded behaviour |
| --- | --- |
| 0 | Original calculation, NOP, sentinel; reset without resuming sentinel |
| 1 | Extended C calculation, persistence, eight IPC cases, final NOP |
| 2 | Store to actual application text |
| 3 | Store to actual application constants |
| 4 | Load from the unmapped stack guard |
| 5 | Branch to aligned private writable data |
| 6 | Branch to aligned immutable constants |
| 7 | Load from the peer private-data PA through its absent lower alias |
| 8 | Branch to an existing valid diagnostic diagnostic yield SVC |

Physical/diagnostic targets are supplied only through the test-owned
private control record. No general physical-address application interface
is added. The execution mechanism does not know these modes or symbols.

## Execution and genuine IPC

Mode 1 retains a 32-byte volatile automatic buffer across syscall slices.
At phase 1 it suspends on NOP. After resumption it verifies status/result,
stack sentinel and persistent globals, then advances the globals to 7 and
48. Phases 2 through 9 issue these IPC_CALLs to the existing echo endpoint:

| Phase | Request | Reply | Expected result |
| --- | --- | --- | --- |
| 2 | Actual constants, 16 bytes | Global buffer | OK, 16 bytes |
| 3 | Global buffer, 16 bytes | Live stack buffer | OK, 16 bytes |
| 4 | Global buffer, 16 bytes | Same buffer + 4 | OK, staged original bytes |
| 5 | Actual constants | Constants | EFAULT, zero result |
| 6 | Actual constants | Application text | EFAULT, zero result |
| 7 | Application text | Global buffer | EFAULT, zero result |
| 8 | Constant end-1, length 2 | Global buffer | EFAULT, zero result |
| 9 | One constant byte | Writable end-1, capacity 2 | EFAULT, zero result |

The echo sender mask permits both static context IDs; it is unchanged.
For every successful reply C checks all 16 bytes after resumption, not just
kernel status. It checks status/result and persistent globals for every
call, plus a stack guard byte beyond the reply. Overlap expectations use
original constants, independent of the overwritten request.

`acceptance_call` is a diagnostic-only AAPCS64 assembly bridge. Seven
integer C arguments arrive in x0..x6; it moves the operation into x8 and
arguments into x0..x5, executes `svc #0`, and returns the status/result
structure in x0/x1. It touches no callee-saved register or stack. The
external C call expresses ordinary caller-saved and memory effects;
volatile accesses retain the required observations. Application compilation
stages only the explicit syscall, IPC and console ABI header allowlist, with no
kernel include path or kernel exports.

The kernel checks the actual pending operation, arguments, linked
continuation and live private SP. It calls production `syscall_service()`
without substituting arguments. That claims the real syscall, dispatches
IPC, validates full ranges, stages, publishes and completes it. The next
explicit resume lets C consume the reply. Completion may change only
x0/x1; the verifier compares the remainder of the pending frame. Rejected
IPC additionally compares the complete caller data page before/after
service. Existing transport tests retain comprehensive invocation-count
and error-precedence checks; there is no new production tracing counter.

At phase 10 C has verified all eight IPC results plus NOP/persistence
(mask `0x1ff`), recorded no failures and issued its final NOP at the linked
completion site. The verifier completes that syscall and resets the
YIELDED context. It never resumes the sentinel. This is not EXIT or
normal application termination.

The sequence admits both IDs, steps context 0 through phases 1 and 2,
then context 1 through phase 1, and alternates the remaining unequal
histories. Before start, entry, service, reset and restart it snapshots the
inactive peer's complete data/stack pages, frame and semantic context
information. It verifies preservation after each operation, shared
immutable bytes, distinct private backing and unique instances. Restart
after success or fault must restore the exact template, zero BSS/unused
capacity/stack and fresh identity. Existing admission/copy tests retain
both directions of diagnostic/application reuse and authority rejection.

## Actual protection faults

The independent assembly contains explicit `str xzr,[x1]`, `ldr x0,[x1]`
and `br x1` sites, followed where relevant by sentinel BRKs. No undefined
C dereference, const write or invalid C function call creates these tests.
Each mode is tested with both faulting IDs and a suspended application peer.

| Case | EC | FSC / direction | PC / FAR |
| --- | --- | --- | --- |
| Text/constant store | 0x24 | 0x0f, WnR=1 | Store / target |
| Guard load | 0x24 | 0x05, WnR=0 | Load / guard |
| Data/constant fetch | 0x20 | 0x0f | Fetch target / target |
| Peer data PA load | 0x24 | 0x07, WnR=0 | Load / peer PA |
| Diagnostic SVC | 0x15 | ESR 0x56000040 | Post-SVC / invalid FAR |

EC 0x24 is a lower-EL data abort; 0x20 is a lower-EL instruction abort.
FSC 0x0f is L3 permission, 0x05 L1 translation and 0x07 L3 translation.

The guard is in an absent L1 entry below the stack; private backing remains
inside the linked image. Low aliases in the diagnostic code block have
no L3 leaf; aliases outside it have no L2 entry. Expected fault levels
come from linked layout, not from walking the tables under test. Permission
cases target aligned mapped addresses. Instruction abort PC is the failed
fetch target, not the preceding branch. The diagnostic site is checked against
the unchanged classifier: DIAGNOSTIC would yield, APPLICATION must fault.
The sealed mapping superset does not isolate executable regions from one
another; software workload authority remains distinct.

The verifier checks instance/workload, selected/trapped/restored roots,
vector 8, saved EL0t/DAIF/SP, exact PC, EC/IL/FSC/WnR, valid FAR where
applicable, immutable bytes and complete peer state. Unexpectedly completing
a prohibited store and reaching BRK fails the exact instruction/category
checks. Faulted instances are never resumed. The peer then consumes its
NOP and reaches an actual IPC suspension, proving continued progress;
the faulted owner is explicitly reset/restarted and its template checked.

## Resource and command boundaries

The application uses the fixed text/constants/private-data/stack layout.
Its C workload runs through bounded foreground entries; a step limit does
not preempt an application that never traps. USB and MIDI are serviced
between entries. The [build](testing.md) and [console](console.md) guides
provide application selection and command usage.

The symbol metadata is published separately as
`application.acceptance.json`, tied to the validated ELF hash. Only the
explicit trusted acceptance diagnostic selection generates its header or
compiles this workload-specific protocol. A generic build reports
`Application execution: UNAVAILABLE (acceptance contract).` and likewise
reports termination unavailable; generic image validity does not inspect
these symbols or execute these workload phases.
