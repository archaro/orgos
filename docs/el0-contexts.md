# Two static EL0 contexts

OrgOS provides exactly two contexts, IDs 0 and 1. A fixed development
procedure explicitly resumes bounded diagnostic slices. The normal
calculation program yields five times and exits on resumption six with
result 42. There is no scheduler, resumable preemption, dynamic loading or
allocation of contexts. The
[automatic console execution](terminal.md#application-input-and-trusted-output)
coordinates one application entry per foreground iteration after USB/MIDI
service.

## Execution and workload ownership

Configured table capacity is `PROCESS_CAPACITY` in `process_limits.h`, with
`EL0_CONTEXT_COUNT` retained as its internal context spelling. Application
virtual addresses and capacities remain in `el0_layout.h`. Table capacity
is still two; changing that definition alone is unsupported.

Remaining static assumptions have distinct roles:

- Retain single-core explicit execution, sealed mappings and exact audits.
- Fixed application VAs, per-image capacities and exclusive domain grants
  are bounded policy, independent of the number of processes.
- Generalize the literal two-root registry, endpoint sender masks,
  context-indexed cleanup/observations and public two-slot decoding before
  increasing capacity.
- Replace static private stack/data and user-table storage before retiring
  their linker reservations.
- Fixed pair diagnostics may continue selecting two test participants, but
  `1 - id` does not describe general process relationships. The two IRQ
  observation rows represent EL1/EL0 paths and are not process capacity.

Trusted management uses [exact process references](instance-lifetime.md).
Neither the slot number nor a reference supplies resource authority.

`el0_context.c` owns the two execution slots, persistent raw frames,
lifecycle, stack ownership, selected address spaces and trusted EL1
return transitions. Its diagnostic initial frame comes from trusted kernel
code:
the PC must be aligned within the linked user-code page, SP/SP_EL0 must
agree and be aligned within the fixed stack extent, and SPSR must select
EL0t with only NZCV supplied. DAIF comes from the trusted EL1 continuation.
Admission clears the owned stack and application-data backing pages without
restoring the application initialised-data template. The separate
`el0_context_start_application()` interface restores that template and
constructs a zero-register initial frame from the trusted image; see
[application admission](application-admission.md).

APPLICATION entries arm the [execution watchdog](execution-watchdog.md).
Its IRQ saves a distinct original interrupted frame, restores the trusted
continuation and leaves a transient INTERRUPTED state. Foreground policy
terminates it as EXECUTION_TIMEOUT with normal cleanup/reuse barriers.
Diagnostic workload entry/yield/fault contracts remain unchanged.

`el0_context_diag.c` selects the fixed programs, seeds register patterns
and fault targets, checks resumed snapshots/progress/stack guards and
decides diagnostic PASS/FAIL. Its separate state contains only the
variant and verification results; lifecycle and saved frames are not
duplicated. Read-only frame/info snapshots keep private execution storage
out of the diagnostic interface. `user_space.c` owns the permanent static
provisioning and per-space descriptions. `el0_stack.c` observes their trusted
backing aliases and probes explicit selected/peer descriptions, never
aliases derived from user SP or binary peer inference.

Fixed development procedures call the diagnostic interface. Production
firmware excludes diagnostic payloads, oracles and admission entries.
Automatic console supervision admits/resumes only APPLICATION work.
`el0_context_policy.h` is a
single direct, statically linked diagnostic SVC-classification interface
implemented by that diagnostic; there is no callback registry. General
`svc #0` admission belongs to the execution mechanism, with
[foreground system-call dispatch](syscalls.md) after the trusted return.
The mechanism establishes exception ownership before either admission.
`el0_context.S` performs the register/continuation transition;
`el0_context_diag.S` contains the fixed EL0 payload. Both use the
same exception-frame layout and assembly return path.

Every successful start assigns a unique, nonzero instance ID. Reset leaves
an EMPTY slot with instance zero; another start never reuses an old ID.
Counter exhaustion rejects start. Instance IDs are kernel observations, not
user capabilities. Calculation verdicts belong to one instance; EL0 `el0ctx
status` reports them only when applicable. Diagnostic resume refuses a
generic workload, even if it uses the same code address. Generic context
reset requires no diagnostic wrapper.

Each context owns its full saved exception frame, lifecycle, counters,
result and fault record. States are EMPTY, READY, RUNNING, YIELDED,
EXITED, FAULTED and SYSCALL. Start accepts EMPTY or reclaimed EXITED;
raw resume accepts READY or YIELDED. SYSCALL owns a request and cannot resume
until foreground completion changes it to YIELDED, without incrementing
yields or changing the calculation result. FAULTED requires reset. Reset
clears only the selected slot, including any unclaimed pending call.
Mutation during an active transition or foreground service claim rejects.

Trusted foreground buffer access is available through
[`user_memory.h`](../src/user_memory.h). READY/YIELDED/SYSCALL private stack
buffers are admitted with idle TTBR0 selected; copies use the correct
context's high backing alias. See [controlled user memory](user-memory.md)
for range, ownership and all-or-nothing rejection contracts.

[IPC calls](ipc.md) use the existing SYSCALL suspension and foreground
claim without additional lifecycle or saved-frame storage. The dispatcher
invokes only EL1 endpoints, then completes through the same x0/x1 interface.

Each context owns an independent user-only TTBR0 root. Both share the
low RO diagnostic executable page and embedded application text/constants.
Each also has four contiguous private RW/XN application data pages. They
use stack VA `0x800000000..0x800001000`,
backed by different reserved physical pages. Kernel accesses use high
backing pointers. User physical aliases of either stack are absent.
TTBR1 owns the entire privileged kernel; the idle TTBR0 root is empty.

On entry the kernel saves a high EL1 continuation on its permanent high
stack. A yield, system call, exit or owned fault saves user state,
restores idle TTBR0 and returns through that trusted high frame. Transient
transition pointers expire before the switch returns. USB/MIDI continue in the
foreground between resume commands; they are not serviced inside EL0.

The fixed `context-fault`, `context-cross` and `context-alias` procedures
select contained negative
variants. They yield once with result 7, then fault on their second
resume. The respective targets are kernel data, the peer physical stack
and the context's own physical stack alias. All are absent lower L3
entries and require the exact read translation fault derived from the
linked diagnostic block: ESR `0x92000007` inside that block or
`0x92000006` outside it, with
exact test PC and FAR verification. Faults terminate the context rather
than skipping an arbitrary instruction. The peer remains usable.

## Invocation and recovery

Select `contexts`, `context-fault`, `context-cross` or `context-alias` in
trusted development firmware. The coordinator checks Idle/EMPTY admission,
exercises both owner choices and independent peer progress, prints exact
fault evidence, and resets only its test-owned contexts. The catalogue
specifies build/boot selection; no UART diagnostic start/resume exists.

EL0 `el0ctx status` uses public observations. Native admission/resume/reset
remain trusted mechanisms used by automatic supervision and fixed
procedures. No privileged interactive command exposes them; no application
can select a diagnostic frame or invoke a privileged test.

## Mapping and stack validation

Each user root has five reserved table pages: a root and two L2/L3 pairs
for the diagnostic code and common stack/application regions. The code
L3 attaches to the low L2 block containing its linked VA = PA page; it
need not occupy block zero. The idle
root is a separate
empty page. CPU access to table storage uses high pointers; descriptors
and TTBR values contain physical addresses. No user root maps privileged
kernel RAM or Device windows in its lower region.

The stack occupies `0x800000000..0x800001000` (top exclusive). Entry probes
require hardware EL0 read/write translation to the owner's backing,
RW/XN attributes and absent own/peer physical aliases. Absent alias probes
require fault status 7. User SP cannot identify the owner because both
contexts use the same VA; context identity and the selected root do so.
Kernel inspection uses a trusted high backing pointer, never saved user SP.

## Ownership and fault handling

`active` identifies the context executing a slice. `kernel_return` borrows
that switch's trusted frame on the high EL1 stack. Neither is persistent
user state; both expire before the switch returns. Saved kernel PC, FP,
LR, SP and mode are restored from trusted EL1 storage.

Diagnostic yield and exit SVCs require DIAGNOSTIC workload identity, then the
fixed diagnostic immediates, exact
SVC syndrome and an aligned PC within the linked diagnostic program range.
The system-call diagnostic additionally admits only its exact exit site.
The IPC client integration workload has an equivalent exact exit site;
its normal and diagnostic-failure exits do not admit other diagnostic SVCs.
General `svc #0` has no diagnostic-site restriction and suspends rather
than executing a handler inside the exception path.
The diagnostic verifier separately checks the exact expected return labels.
An owned lower synchronous fault terminates the
running context and retains its entire frame, including raw ESR/FAR.
Unowned exceptions, EL1 faults and SError remain fatal. Fault-address
validity is reported separately; an unavailable FAR is not invented.
The diagnostic fault variants additionally check their exact instruction,
status and target before inspecting fixed high backing and reporting PASS.
Unexpected owned faults retain their raw frame without reading user
memory. These checks do not authorize resuming the faulting instruction.

This mechanism is separate from the serial `el0` test, which uses context
0's stack only while it is unowned. A ready, yielded, pending-call or
faulted context 0 must be reset before that stack is available to `el0`.

[`ipc integration`](ipc-integration.md) explicitly steps two private clients
through production IPC calls and resumed verification. It compares the
inactive peer's whole page, frame and lifecycle at every step, including
after owned BRK containment and reset/reuse. It adds no lifecycle state,
scheduling policy or transport-specific logic to the execution mechanism.

See [console diagnostics](testing.md),
[address contracts](address-spaces.md),
[the serial EL0 test](el0-testing.md) and
[exception ownership](exceptions.md). The implementation is in
[`el0_context.c`](../src/el0_context.c),
[`el0_context.S`](../src/el0_context.S),
[`el0_context_diag.c`](../src/development/el0_context_diag.c),
[`el0_context_diag.S`](../src/development/el0_context_diag.S) and
[`el0_stack.c`](../src/el0_stack.c).

## Reusing the interfaces

Trusted kernel code prepares an initial frame and calls
`el0_context_start()`. Raw `el0_context_resume()` runs one entry and returns
at a yield, pending call, exit or owned fault. `syscall_resume()` also
services a pending call before returning to foreground code; it does not
re-enter EL0 automatically. Context identity, return frames and service
claims remain mechanism-owned. Public snapshots are copies, not mutable
frames. Reset/reuse is an explicit owner decision.

Application code can use the assembly-compatible [syscall ABI](syscalls.md)
and [IPC ABI](ipc.md). Kernel endpoints use static descriptors with
explicit caller admission and kernel staging buffers. Controlled completion
writes only status/result before a later explicit resumption. Owned faults
retain their records and require reset; arbitrary instructions are never
skipped to recover an application.

APPLICATION instances can terminate through [EXIT](application-termination.md).
[Reusable startup](application-startup.md) and typed syscall/IPC wrappers
serve ordinary C applications. There is no general loader or full libc.
Restricted diagnostic exits and explicit resumption belong to trusted
fixed-procedure policy.
The diagnostic-frame API admits only the diagnostic executable page.
Image-aware application admission separately selects its trusted entry.
Workload identity and image/backing association persist across suspension
and are cleared by reset. Controlled copies are workload-specific: diagnostics
remain stack-only; applications additionally admit private data and
read-only constant content. There is no userspace heap. See
[EL0 placement constraints][placement].
Independent execution, memory, syscall and transport diagnostics must
remain usable alongside application work.

[placement]: higher-half-kernel.md#el0-code-and-data-placement

Historical architectural records follow the
[execution evidence contract](execution-evidence.md). Original-space
inspection and exact owner/entry attribution happen before restoration
and ownership loss. Retained reads use copied values, including mapping
outcomes and trusted continuation evidence, without revisiting old user
roots or backing. Invalid user PC/SP validation is evidence, not by itself
a kernel failure. These records never replace live MMU validation or
resource-reclamation barriers.
