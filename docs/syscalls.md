# EL0 system calls

OrgOS provides a synchronous AArch64 system-call ABI for owned static EL0
contexts. NOP, GET_CONTEXT_ID, bounded IPC_CALL to static EL1 endpoints
and APPLICATION-only EXIT are implemented. There is no scheduler, dynamic loading, service discovery
or hardware/application service binding.

## ABI

The assembly-compatible constants are in
[`syscall_abi.h`](../src/syscall_abi.h). They contain no kernel structures.

| Item | Convention |
| --- | --- |
| Instruction | `svc #0` |
| Operation | Unsigned 64-bit `x8` |
| Arguments | Six unsigned 64-bit values in `x0` through `x5` |
| Status | Signed 64-bit `x0` |
| Result | Unsigned 64-bit `x1`; zero on failure |
| Preserved | `x2` through `x30`, SP_EL0 and saved PSTATE |
| Return PC | Saved ELR already follows SVC; completion never advances it |

Negative statuses use the two's-complement 64-bit register representation:
ENOSYS is `0xffffffffffffffff`, EINVAL is `0xfffffffffffffffe`. These are
OrgOS values, independent of POSIX errno. Interpret returned x0 as signed.
Preservation covers NZCV and the applicable saved processor-state fields,
including the inherited DAIF masks. No FP/SIMD context is supported.

| Operation | Number | Arguments | Successful result |
| --- | --- | --- | --- |
| `SYSCALL_NOP` | 0 | All six zero | 0 |
| `SYSCALL_GET_CONTEXT_ID` | 1 | All six zero | Trusted caller ID, 0 or 1 |
| `SYSCALL_IPC_CALL` | 2 | [IPC arguments](ipc.md) | Reply length |
| `SYSCALL_EXIT` | 3 | Canonical signed-32 x0; x1-x5 zero | No EL0 return |

`SYSCALL_OK` is 0, `SYSCALL_ENOSYS` is -1 and `SYSCALL_EINVAL` is -2.
NOP/GET_CONTEXT_ID reject any nonzero argument with EINVAL. IPC_CALL adds
EFAULT (-3), EMSGSIZE (-4), ENOENT (-5), EACCES (-6) and ENOBUFS (-7),
using the same status namespace. See [IPC](ipc.md) for validation order,
empty-buffer conventions and the static echo endpoint. Unknown 64-bit
operations return ENOSYS, regardless of arguments. Operation decoding
never truncates to 32 bits. All errors return result zero, preserve the
non-result registers and allow subsequent valid calls. Identity comes
from kernel-owned execution state; an argument cannot select the caller.

## Admission and suspension

`el0_context.c` establishes an active RUNNING context, a live trusted EL1
continuation, lower AArch64 synchronous vector 8, EL0t saved mode and the
caller's actual TTBR0 root. Only then does exact ESR `0x56000000` admit
the general ABI: EC 0x15, AArch64 instruction length and immediate zero.
No diagnostic program range or return label restricts this convention.

The mechanism saves the complete frame and changes RUNNING to SYSCALL.
That explicit state is the outstanding request; operation/arguments stay
in the existing saved frame, with no persistent request-register copy.
It does not increment cooperative yields or change the calculation result.
The handler restores idle TTBR0, installs only the trusted EL1 return
frame and expires both transient transition pointers before returning.
No operation handler runs in the exception handler.

Unsupported SVC immediates remain contained owned faults. Legacy 0x40 and
0x41 additionally require DIAGNOSTIC workload identity and retain their
diagnostic syndrome/program-range restrictions. Branching into a diagnostic
site cannot grant an APPLICATION instance this authority. Only
the finite system-call and IPC-client diagnostics' exact exit resume sites
additionally admit 0x41; other sites remain faults. Serial `el0` and
EL1 `svc` retain their independent exact-site policies. Unowned exceptions,
EL1 faults and SError remain fatal.

## Foreground ownership and completion

Kernel callers use [`syscall.h`](../src/syscall.h):

- `syscall_resume(id)` performs one bounded context entry, then services
  a captured call if present, and returns to its foreground caller.
- `syscall_service(id)` services one already pending request without EL0
  entry. It returns false for no eligible request or an environment error.
  An ABI error such as ENOSYS is a successfully serviced request.

Raw `el0_context_resume()` remains the execution mechanism: it can return
with a request pending but refuses to re-enter SYSCALL. Its caller must
service that request before another resume. No path loops internally to
execute successive calls. EL0 observes installed return registers only
on its next explicit entry. This diagnostic stepping policy is not part
of the user-visible ABI: the call remains synchronous to its EL0 client.

The context owner provides kernel-only begin/complete operations. Begin
requires SYSCALL, expired transition pointers, idle TTBR0 and the caller's
original sealed address space/private backing. It copies the operation
and six arguments for foreground dispatch and establishes one service
claim on the persistent slot. No pointer to a saved or transient frame
escapes. Start/reset/resume and another begin are rejected while a claim
is held, including on the peer. This prevents reset/reuse during service.

The static dispatcher receives the trusted caller ID and untrusted copied
values. Known-operation argument checks precede execution. It has no
mutable frame interface. Completion requires the same claimed pending
context, changes only saved x0/x1, forces result zero on error, changes
SYSCALL to YIELDED and clears the claim. It leaves ELR, SP, SPSR, all other
registers, cooperative yields and calculation result untouched. Wrong,
unclaimed and duplicate completions fail. Completion operations are
trusted internal foreground interfaces, not user capabilities or tokens.

Service admission performs the full pinned mapping/topology audit. During
that same synchronous claim, copies and ownership queries recheck live
registers, root/registration state, instance and backing identity without
repeating the complete table walk. Tables remain sealed; mutation APIs
reject sealed spaces. Returning completion and EXIT both require another
full audit before changing saved results or lifecycle state. Failure retains
the request/claim and the production dispatcher takes its invariant-failure
path. No result is cached across claims, EL0 entries or root changes.
A nonempty echo service therefore performs two full readiness audits rather
than seven. Root-switch audits and explicit kmap audits remain unchanged;
this does not establish a measured Pi latency improvement.

An unclaimed pending call may be explicitly reset; reset discards both
the saved frame and pending state. EMPTY, READY, EXITED and FAULTED cannot
revive or complete that call. Requests and claims have no asynchronous
lifetime, generations or dynamic allocations. A trusted service owner
must finish its claim before leaving its synchronous service scope.

The existing [user-memory API](user-memory.md) narrowly admits SYSCALL
alongside READY/YIELDED. It works while the service claim is held, using
workload-specific stack/data/constant range checks and trusted high aliases,
with no root
switch. RUNNING and any active transition still reject access. IPC_CALL
uses this same path for its bounded request/reply buffers; NOP and caller
identification transfer no buffers.

## Application termination

EXIT first rejects non-APPLICATION identity with EACCES, then invalid
status encoding or nonzero unused arguments with EINVAL. Rejections use
ordinary returning completion. Successful EXIT preserves the captured
frame and completes directly to EXITED through the context owner. Signed
application status is separate from syscall status and legacy result.
See [the complete termination contract](application-termination.md).

The dispatcher represents returning and terminating outcomes explicitly;
`syscall_service()` invokes exactly one corresponding completion operation.
Failure after admitted dispatch is a fatal kernel invariant violation.
A handled exit returns true from service/resume, including nonzero status;
no automatic EL0 re-entry occurs.

## Diagnostic and acceptance

`syscall test` requires both slots EMPTY and healthy idle mappings. It
refuses existing workloads/results without implicitly resetting them.
Only fixed test-owned contexts are reset on completion or failure; an
aggregate failure remains a failure after cleanup. No arbitrary request,
completion or frame-mutation console interface is provided.

The actual finite EL0 workload invokes 21 successive `svc #0` calls per
context, independently and interleaved, before its narrowly admitted exit:

- NOP and GET_CONTEXT_ID, with successful calls after rejected calls.
- Unknown operation 4, UINT64_MAX and NOP/GET_CONTEXT_ID with bit 32 set.
- Each of six argument positions nonzero, separately for both operations.
- Attempted peer identity: nonzero is EINVAL; zero still returns the real
  caller identity and never selects context 0 for caller 1.
- Known x2-x30 patterns/arguments, full saved PSTATE, SP_EL0, actual user
  root on each entry/trap and idle root after return. Completion's saved
  PC is checked against the instruction immediately following SVC.
- All resumed GPRs are stored before scratch use; snapshots verify actual
  EL0-observed status/result and preservation, including after the last
  call. The existing assembly checks trusted kernel register preservation.

Focused tests use real raw EL0 traps to leave both requests pending. They
check pre-completion resume rejection, single service ownership, wrong
completion while the peer is also pending, duplicate/unclaimed completion,
invalid IDs, NULL request output, inactive/faulted requests, reset/reuse,
completion limited to x0/x1 and foreground user-memory validation. Peer
frames, lifecycle and backing are compared around calls and faults.
Unsupported immediates 0x42, 0x40/0x41 at unapproved sites and an unexpected
BRK are contained; the peer remains usable. Each independent fault case
uses the production ownership path rather than synthetic exception input.

RUNNING/active-transition rejection and unowned/EL1/SError fatal paths are
source-inspected, not dynamically provoked or reported as dynamic PASS.
There is no permanent exception-handler test hook. A clean image build
proves compilation/linkage; the diagnostic must run on the Pi to establish
synthetic target results. Physical USB-MIDI compatibility requires its own
independent delivery checks. See the
[exact Pi procedure](higher-half-testing.md#el0-system-calls).

## Application lifecycle constraints

The general ABI provides NOP, GET_CONTEXT_ID, IPC_CALL and APPLICATION-only
EXIT. Fixed diagnostic workloads retain their restricted legacy exit
sites. An application cannot treat an arbitrary legacy exit SVC as a
termination service. The [application-facing C interfaces](
application-runtime.md) wrap this ABI without changing it.
[Reusable startup](application-startup.md) calls ordinary main() and passes
its signed int result through orgos_exit.
Foreground stepping remains kernel policy, not a user-visible scheduler ABI.
