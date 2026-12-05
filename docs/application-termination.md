# Normal application termination

APPLICATION instances terminate through `SYSCALL_EXIT` (3), using the
existing `svc #0` ABI and foreground service claim. The acceptance image
remains the default selection. Its calculation/NOP/BRK, IPC and protection
modes are unchanged. [Reusable startup](application-startup.md) sends main()
returns through the same `orgos_exit(int)` wrapper and EXIT service used by
explicit application completion. There is no scheduler or general loader.

## Argument and rejection contract

The full-width x8 selects EXIT. x0 must be the canonical 64-bit sign
extension of a signed 32-bit status; x1 through x5 must be zero.

| Signed status | x0 encoding |
| --- | --- |
| 0 | `0x0000000000000000` |
| 1 | `0x0000000000000001` |
| INT32_MAX | `0x000000007fffffff` |
| -1 | `0xffffffffffffffff` |
| INT32_MIN | `0xffffffff80000000` |

After establishing the trusted claim, the dispatcher first checks workload
identity: a non-APPLICATION caller receives EACCES, even with invalid
arguments. It then checks encoding and unused arguments: invalid input
receives EINVAL. In particular, `0x00000000ffffffff`,
`0x0000000080000000` and `0xffffffff7fffffff` are invalid.
Validation uses full-width intervals. Negative decoding subtracts the
negative interval base before a representable conversion; it does not
rely on out-of-range unsigned-to-signed narrowing.

Rejected EXIT is an ordinary returning syscall: x0 holds the signed
error, x1 is zero, other frame fields are preserved, the claim is released
and the caller can resume. Rejection records no completion reason.
Any signed application status, including a negative status, can instead
be a successful termination. It is never interpreted as a syscall error.

## Lifecycle and ownership

`syscall.c` represents returning and terminating outcomes explicitly.
It has no mutable context pointer. After dispatch, exactly one operation
of the existing context owner completes the claim:

| Event | Transition | Frame handling |
| --- | --- | --- |
| Returning call/rejected EXIT | SYSCALL to YIELDED | Only x0/x1 change |
| Successful EXIT | SYSCALL to EXITED | Entire frame retained |
| Approved legacy exit | RUNNING to EXITED | Existing legacy frame |
| Owned synchronous fault | RUNNING to FAULTED | Raw fault retained |

`el0_context_syscall_exit(id, status)` requires the current claim, SYSCALL
state, original admitted environment and APPLICATION identity. It records
`EL0_COMPLETION_APPLICATION_EXIT` and `int32_t exit_status`, transitions
straight to EXITED and clears the claim exactly once. It preserves image,
backing association, instance, saved frame, legacy result and yields.
No peer state or memory changes. No automatic reset or resumption occurs.

Wrong IDs, absent/wrong/duplicate claims, ineligible workloads and other
lifecycle states reject this trusted interface with false and no mutation.
An unexpected completion failure after admitted dispatch is a fatal kernel
invariant violation. `syscall_service()` and `syscall_resume()` return true
for a handled EXIT regardless of its application status, and false for an
ineligible entry/service request. They do not re-enter after service.

The copied context snapshot exposes completion reason and signed status.
Only APPLICATION_EXIT makes exit_status meaningful. The existing result
field remains the legacy diagnostic value. Context status displays signed
application exit status only with the application completion reason;
legacy results and owned faults retain their distinct reporting.

## Retention and reuse

EXITED cannot resume or use controlled copies. It releases backing
ownership under the existing rules. Instance, completion reason/status,
saved frame and execution observations remain until reset or successful
start. Rejected starts preserve them.

Private bytes have a shorter lifetime: serial `el0` may reuse context 0's
released stack and application-data page while its EXITED record remains.
That reuse does not change its retained frame or status. A saved SP does
not promise that the old stack contents still exist. Controlled copies
remain ineligible after reuse; trusted fixed diagnostics use backing
accessors only as test oracles.

Direct start from EXITED assigns a fresh nonzero instance, clears old
completion observations, scrubs both private pages, restores initialized
data and publishes the deterministic READY frame. Reset clears retained
observations without an immediate-scrub promise. FAULTED still requires
explicit reset before restart. Legacy SVC admission is unchanged.

## Diagnostics and evidence

Run `el0ctx application termination` with both slots EMPTY and idle
mappings. The command uses the existing acceptance control protocol,
entry and assembly bridge. Each ID executes actual EXIT calls for zero,
positive, negative, INT32_MAX and INT32_MIN statuses. Context 0 first
receives EINVAL for a noncanonical status, resumes C, verifies error/zero
result and then submits a valid EXIT. Context 1 exits while context 0 is
still suspended. An explicit phase-99 unexpected-return path must never
execute; a NOP or contained BRK cannot count as normal exit.

The diagnostic compares inactive peer pages, frame and semantic context
observations using existing snapshot storage. It checks exact retained
frames, signed statuses, released claims, blocked resumption and copies,
rejected-start preservation, serial backing reuse, direct restart and
memory initialization. Diagnostic-page callers execute EXIT with invalid
arguments and must receive EACCES before becoming a distinct contained
BRK fault on deliberate resumption. Legacy calculation exits retain result
42 and the legacy completion reason. Only test-owned instances are reset.

Expected final marker: `Application termination test: PASS`, zero failures,
both slots EMPTY and idle higher-half mappings intact. Per-status lines
identify each context and signed status. USB/MIDI foreground service runs
between application steps. A nontrapping application can still starve it.

Host checks, from the repository root:

```sh
python3 -B tests/application_exit_test.py
python3 -B tests/context_admission_test.py
python3 -B tests/user_memory_test.py
python3 -B tests/application_execution_test.py
python3 -B tests/user_image_test.py
python3 -B tests/embedded_image_test.py
```

The exit fixture exercises production dispatch/context code with simulated
MMU and traps under undefined-behaviour sanitization. It covers signed
boundaries and a deterministic domain sample, invalid high bits, every
unused argument, admission precedence, wrong/absent/peer/duplicate claims,
completion ordering, frame/peer retention, restart and the admitted
completion-failure panic path. It does not exhaust all 2^32 statuses.
The C workload fixture calibrates unexpected-return detection. Linked
instruction checks establish bridge/SVC and diagnostic marker presence.
None establishes actual AArch64 execution or physical protection.
Use the [Pi procedure](higher-half-testing.md#normal-application-termination)
for target acceptance. Hardware results remain pending developer execution.
