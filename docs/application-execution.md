# Independent C execution acceptance

`el0ctx application execution` tests the independently linked GNU17
application through the existing image-aware admission, owned EL0 traps,
foreground syscall dispatch, copied IPC and fault-containment paths. It
requires both static slots EMPTY and valid idle mappings, owns only the
instances it admits, and explicitly resets them on completion or failure.
It adds no production process, runtime, syscall or endpoint interface.

## Coverage and existing tests

The consolidated command covers the remaining execution properties; it
does not repeat the comprehensive admission, copy or transport matrices.

| Requirement | Host evidence | Pi acceptance pending |
| --- | --- | --- |
| Independent artifact | Build/static audits | Boot embedded image |
| C calls and accesses | Disassembly/opcodes | Execution command |
| Admission/ownership | Native fixture | Application tests 0/1 |
| Copy policy/bounds | Native fixture | `usermem test` |
| IPC staging/rejection | Native fixture | `ipc test` |
| C byte checks | Actual C/mock bridge | Execution command |
| Asymmetric instances | Source inspected | Execution command |
| Application IPC | Linked C inspected | Execution command |
| Protection instructions | Opcodes inspected | Execution command |
| Diagnostic IPC clients | Existing tests | `ipc integration` |
| Application IRQ | Existing observer | Asynchronous activity |
| Physical USB-MIDI | Unchanged services | Independent peer |
| Runtime/loader/services | Outside scope | Outside scope |

Native mocks do not execute AArch64 instructions, deliver exceptions or
establish MMU protection. Translation probes observe hardware translations
but do not substitute for actual faulting instructions. All new hardware
execution results remain pending developer acceptance on the Pi.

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
| 8 | Branch to an existing valid diagnostic legacy yield SVC |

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
original constants, independent of the overwritten request. A native
corrupted-reply calibration must produce application failure.

`acceptance_call` is a diagnostic-only AAPCS64 assembly bridge. Seven
integer C arguments arrive in x0..x6; it moves the operation into x8 and
arguments into x0..x5, executes `svc #0`, and returns the status/result
structure in x0/x1. It touches no callee-saved register or stack. The
external C call expresses ordinary caller-saved and memory effects;
volatile accesses retain the required observations. Application compilation
stages only the explicit syscall and IPC ABI header allowlist, with no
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
| Legacy SVC | 0x15 | ESR 0x56000040 | Post-SVC / invalid FAR |

EC 0x24 is a lower-EL data abort; 0x20 is a lower-EL instruction abort.
FSC 0x0f is L3 permission, 0x05 L1 translation and 0x07 L3 translation.

The guard is in an absent L1 entry below the stack; private backing remains
inside the linked image. Low aliases in the diagnostic code block have
no L3 leaf; aliases outside it have no L2 entry. Expected fault levels
come from linked layout, not from walking the tables under test. Permission
cases target aligned mapped addresses. Instruction abort PC is the failed
fetch target, not the preceding branch. The legacy site is checked against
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

## Resource and execution limits

The current application has 1152 text-content bytes in one 4096-byte text
mapping, 16 constant bytes in one 4096-byte mapping, 8 initialised-data
bytes, 152 BSS bytes, 4096 private writable bytes and a 4096-byte stack.
The compact payload remains 8200 bytes, with changed executable content.

GCC reports C frames of 32 bytes for `acceptance_run`, 16 for `multiply`
and 144 for `exercise`. Disassembly confirms the non-inlined multiplication
call, volatile loads/stores and stack frame. The deepest inspected C path
is `acceptance_run` plus `exercise`, 176 bytes; multiplication is on a
separate 48-byte path. Entry, bridge and fault stubs add no stack storage.
These are inspected call-chain estimates, not measured hardware high-water
marks or a general guarantee for future application changes.

The verifier reuses the admission diagnostic's 17368 bytes of static
snapshots. Its service helper uses one automatic 4096-byte data snapshot;
GCC reports a 4704-byte helper frame. The 720-byte command and 688-byte step
frames and production
IPC staging bring the inspected deepest service path to roughly 7 KiB,
below the permanent 16 KiB stack. USB/MIDI servicing runs after that helper
returns, using main's existing bounded foreground service pattern. No
multiple full private-page snapshots are placed on the kernel stack.

Each slice reaches a bounded syscall or contained fault. This cooperative
workload does not prevent starvation by arbitrary EL0 code. There is no
scheduler or preemption. IRQ observer results are valid only when actually
observed, with a PC in actual application text; absence is not failure.

Historical image measurements were 458752 raw bytes and a complete
physical reservation of
1560576 bytes. The physical reservation ends at `0x1fd000`, leaving 12288 bytes
below the
then-current 2 MiB limit. Those values predate protected-prefix
expansion and are not current artifact addresses. See the current accounting in
[higher-half kernel][kernel-bounds].

[kernel-bounds]: higher-half-kernel.md#image-and-diagnostic-resource-bounds

## Build and acceptance

Run from the repository root:

```sh
make clean
make -j4 all userspace
make userspace-check
make -j4 all userspace
python3 tests/context_admission_test.py
python3 tests/user_memory_test.py
python3 tests/application_execution_test.py
python3 tests/user_image_test.py
python3 tests/embedded_image_test.py
```

The execution script audits linked instructions and diagnostic metadata,
including negative metadata cases, and runs actual C under a synchronous
mock bridge. The other fixtures retain their distinct admission, copy,
IPC, artifact and embedding scopes. The checker rejects generated
acceptance-header corruption before kernel link. GNU ld's synthesised
empty text-relocation section is explicitly named and asserted empty;
the final ELF must still contain no relocations.

Use the [final Pi procedure](higher-half-testing.md#independent-c-execution)
for hardware evidence. Closure of this static execution environment remains
subject to successful developer-executed Pi acceptance.
[Reusable startup](application-startup.md), normal return from main and
typed wrappers are available separately from this private acceptance
protocol. A [termination diagnostic](application-termination.md) exercises
the same EXIT syscall through that protocol. Console services, dynamic
loading, scheduling, preemption and protected services remain separate work.

The symbol metadata is published separately as
`application.acceptance.json`, tied to the validated ELF hash. Only the
explicit trusted acceptance diagnostic selection generates its header or
compiles this workload-specific protocol. A generic build reports
`Application execution: UNAVAILABLE (acceptance contract).` and likewise
reports termination unavailable; generic image validity does not inspect
these symbols or execute these workload phases.
