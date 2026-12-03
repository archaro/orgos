# EL0 IPC integration diagnostic

`ipc integration` runs finite clients through the production echo endpoint,
system-call suspension, foreground dispatch, completion and explicit EL0
resumption. Endpoints still execute at EL1; this is not communication
between independently scheduled user processes. The command complements
`ipc test`, whose transport assertions run in EL1 after real trap setup.

## Client execution and verification

The shared executable contains one compact table-driven client. Each
instance uses its own private page at the same VA. Trusted C prepares
31 argument/status/length vectors, distinct register templates and an
initial record. The client constructs every binary request itself, with
embedded zeros and context-specific contents. Case 1 reads a byte from its
previous verified reply, XORs it with `0x5a`, then generates the next payload
from that value. This data dependency executes at EL0.

Before each SVC, EL0 fills a guarded 512-byte arena and separately builds
its complete expected arena. For success, expected reply bytes come from
the original request, before any publication. This handles identical and
partially overlapping buffers. For errors or empty replies, the expected
arena remains unchanged. Invalid addresses appear only as register
arguments: the client never loads from them.

After SVC, the client stores all x0-x30 before borrowing any register as
scratch, then captures NZCV and SP without changing flags first. It
compares x2-x30, SP and NZCV against its pre-SVC snapshot, consumes actual
returned x0/x1, and compares every arena byte against its own expected
arena. That comparison includes request/reply bytes, unused capacity,
surrounding guards and the last valid page byte. It records a verified-case
bit, increments completed/continuation counts and continues. A mismatch
records the first failure kind/detail and takes a failure exit.

The cases cover one byte, binary/unaligned/exact/larger-capacity messages,
256-byte messages, a shorter message after a larger one, empty requests
after nonempty requests, overlapping buffers and a final success after
errors. Actual resumed EL0 execution checks ENOSYS, EINVAL, EFAULT,
EMSGSIZE, ENOENT and ENOBUFS, including full-width identifiers/sizes,
boundary-crossing capacities, physical aliases and a privileged address.
EACCES remains covered by the private admission fixture in `ipc test`;
there is no denied endpoint in the production namespace.

| Cases | Purpose |
| --- | --- |
| 0..4 | One byte, derived 13-byte request, binary 37, maximum 256, shorter 7 |
| 5..6 | Empty request/reply and empty request with nonempty reply capacity |
| 7..9 | Identical buffers, partial overlap and unaligned buffers |
| 10..11 | Unsupported echo operations, including full-width selector |
| 12..13 | Invalid empty-buffer representations |
| 14..19 | Null buffers, crossing capacity, own/peer PA and kernel VA |
| 20..22 | Oversized request/capacity and full-width request length |
| 23..25 | Reserved, unknown and full-width endpoint identifiers |
| 26..27 | Insufficient capacity and nonempty request with no capacity |
| 28..29 | Full-width oversized capacity and boundary-crossing request |
| 30 | Successful 5-byte request after the errors |

## Independent EL1 oracles and isolation

The harness invokes only `syscall_resume()` for normal client steps. It
does not call transport internals, substitute an endpoint table or install
successful return values. Each call is serviced once and observed by EL0
on the next explicit entry. C independently computes expected messages,
checks the actual arena and the client's expected arena, and compares
immutable templates, vectors and metadata guards.

Every step checks all saved non-result registers, full expected SVC PSTATE,
the exact instruction following SVC, SP_EL0, the actual entry/trap root,
idle-root restoration, kernel preservation checks and released claims.
On re-entry it compares the client's complete GPR snapshot against the
previous completed frame. Client counts, a per-case verification bitmap,
observed status/length and normal-termination marker must match trusted
step counters. Normal exit requires 31 verified cases, 32 entries, zero
ordinary yields, result 42 and the exact admitted exit site. Premature
termination, skipped progress or an unexpected fault cannot report PASS.

Both instances run independently, alternately, and asymmetrically (context
0 makes three calls before context 1 starts). Before/after every entry,
the inactive peer's entire 4096-byte backing, saved frame and lifecycle
fields must be unchanged, including when that peer is READY, YIELDED,
EXITED or FAULTED. Backing inspection uses only trusted static IDs/high
aliases, never saved user SP or arbitrary addresses.

Two fault scenarios exchange the roles. Each client first consumes and
verifies a successful IPC reply; one then consumes its second reply and
executes a deliberate BRK. The harness requires its exact PC, syndrome
`0xf2000000`, owning context and retained raw fault. Resume must reject.
The peer consumes its pending reply and continues IPC. Reset/reuse of the
faulted slot must preserve that communicating peer, and both fresh/remaining
workloads finish normally. No exception-handler hook or fault-PC recovery
is introduced.

A separate verifier calibration flips exactly one test-owned reply byte
while the caller is quiescent after its first call. EL0 must detect byte
offset 241, record failure kind 6, complete zero cases and exit with 1
without its normal-done marker. This expected rejection is reported as
calibration, not as a normal-client PASS. It prevents an omitted byte
verification loop from silently passing. C also checks the captured return
registers and that only the injected arena damage remains.

## Private memory and execution bounds

Offsets are from the private page base `0x800000000`:

| Extent, end exclusive | Purpose |
| --- | --- |
| 0..264 | Resumed x0-x30, NZCV and SP snapshot |
| 272..536 | Pre-SVC snapshot |
| 544..792 | Context-specific register templates |
| 800..928 | Progress, failures, seeds, verification bitmap and last result |
| 960..2944 | 31 fixed 64-byte vectors |
| 3072..3584 | Client-computed expected arena |
| 3584..4096 | Generated request, reply and surrounding guard arena |

All gaps are checked guards. Shared C/assembly definitions and static
assertions cover record fields, vector sizes and nonoverlapping extents.
SP remains at the page base; this leaf assembly workload makes no calls
or additional stack allocations. Only IPC request/reply extents overlap
deliberately. Whole-page C oracles use static storage, not the EL1 stack.
The largest new C frame is 1344 bytes in the Cortex-A72 target build;
the existing permanent EL1 stack remains 16384 bytes.

The new payload occupies 804 bytes. The complete occupied EL0 input extent
is 1976 bytes, with 2120 bytes remaining in its existing 4096-byte page.
The padded output section alone does not measure occupied code. No mapping,
backing reservation, exception frame or transition assembly is expanded.

Normal clients take exactly 32 foreground entries. Fault variants take
three entries before containment; calibration takes two. The complete
command permits exactly 328 entries across its six scenarios and verifies
that all intended entries occurred. Orchestration counters are trusted C
state. Client loops are bounded by 31 cases, 29 preserved-register checks,
512 arena bytes or at most 256 expected reply bytes. A foreground step
limit does not preempt a non-yielding instruction stream; no scheduler or
timer preemption exists.

## Command ownership and results

Both slots must be EMPTY with healthy idle mappings. READY, YIELDED,
SYSCALL, EXITED or FAULTED state causes refusal without resetting existing
workloads/results. The command exclusively owns the available slots while
running, releases any test-owned claim during recoverable diagnostic
cleanup and resets its slots afterwards. Failures remain sticky across
cleanup. Production kernel invariant panics are not caught or recovered.

Normal summaries require each client to report `31/31 verified`,
`failures=0`, `normal=yes`. All six scenario lines and the aggregate must
PASS with `328/328 steps` and zero failures. Failure reports identify the
scenario, context, case and assertion; unexpected exits also print the
client's failure kind/detail. Client failure kinds 1..7 identify register,
SP, NZCV, status, length, arena-byte or vector failures, respectively.
The harness case names the entry being attempted; the client record names
the call being verified, which can be the preceding call.

Source/build checks cannot establish actual EL0 verification. The command
must execute on the physical Pi for that evidence. RUNNING/active-state
guards and fatal kernel-invariant paths remain source-inspected; no such
conditions are injected. Physical USB-MIDI delivery is a separate check.
See [exact Pi acceptance commands](higher-half-testing.md#el0-ipc-integration).
