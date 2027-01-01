# Application C runtime

Ordinary applications define `int main(void)` and use freestanding GNU17
headers from `userspace/include/`. Startup initializes the application
runtime, calls main and passes its signed result to `orgos_exit`. There are
no startup arguments, heap, filesystem or hosted libc. A returned EXIT
triggers a defensive fault rather than continuing an invalid application.

Public interfaces are under `userspace/include/orgos/`:

| Header | Interface |
| --- | --- |
| runtime.h, syscall.h | Status, NOP/yield, timed sleep, bounded event wait, context identity, EXIT |
| ipc.h | Bounded byte-buffer IPC |
| console.h | Nonblocking raw console reads/writes |
| time.h | Monotonic uptime |
| memory.h | Physical inventory, allocation and mapping observations |
| system.h | Architectural/process observations and narrow controls |
| usb.h | USB observations, policy and retained requests |
| midi.h | Logical definitions, resources, event/SysEx I/O and policy |

The syscall bridge supplies compiler memory clobbers and the register ABI.
Clients do not allocate or expose mutable kernel structures. Successful
zero progress is normal for nonblocking console and MIDI operations.
Service calls do not recursively pump the foreground. Return to the caller's
bounded work loop between retries, and do not infer that a failed reply
means a side effect did not occur.

`orgos_yield()` uses the existing validated NOP operation: it ends the current
scheduling opportunity and returns through normal round-robin selection.
It imposes no delay and needs no runnable peer. `orgos_nop()` remains available.

`orgos_sleep_until(deadline_us)` uses absolute microseconds from
`orgos_get_uptime()`, independently of raw hardware time and execution counters.
An already reached deadline succeeds immediately; a future deadline blocks
without retaining a syscall claim. A successful supported sleep never returns
early, but foreground work and synchronous EL1 operations can make it late.

Deadline ordering uses unsigned modulo-2^64 subtraction. A future interval must
be at most `SYSCALL_SLEEP_MAX_US` (2^63-1 microseconds). Exactly 2^63 ahead is
ambiguous and returns EINVAL; the upper half-range is interpreted as past.
Callers must stay within this comparison horizon, including when reusing old
deadlines. Clock arithmetic intentionally wraps: a small future deadline can
cross UINT64_MAX and zero is valid. Reconciliation must occur within the same
half-cycle horizon. An exhausted per-instance wait identity returns ENOBUFS
rather than wrapping.

`orgos_wait(&wait)` selects any nonempty combination of
`SYSCALL_WAIT_TERMINAL` (1), `SYSCALL_WAIT_MIDI` (2) and
`SYSCALL_WAIT_DEADLINE` (4) in `wait.events`. MIDI selects one original exact
owned IN `midi_resource`; unselected resource/deadline fields must be zero.
An explicit deadline flag makes deadline zero valid. Deadline comparison follows
the sleep rules above. No deadline flag means an indefinite event wait.

Success returns a nonzero mask containing every observed satisfied selection,
plus `SYSCALL_WAIT_TERMINAL_LOST` (8) or `SYSCALL_WAIT_MIDI_FAILED` (16) for
failed selected resources. Input and deadline can both be reported; valid input
is never replaced by a timeout-only result. MIDI accepted events, including
retired original-open input and pending ABORT, precede its error indication.
Readiness consumes/reserves nothing. Use the existing nonblocking read/status
operations afterward; another trusted action may have changed state meanwhile.
Handle failures by stopping the affected local activity or explicitly selecting
a new resource. Wait never follows a replacement open or terminal epoch.

Empty/unknown selections, nonzero unselected fields, missing/stale initial MIDI
IDs, OUT resources and ambiguous deadlines return EINVAL. Waiting on another
owner's resource or without current terminal authority returns EACCES. A valid
owned IN resource already disconnected can report readiness for retained input,
then failure. Closure/revocation during an established wait reports failure,
rather than leaving it blocked. The same non-reusing wait-identity limit applies.

Shared memory, string, formatting and numeric parsing support lives in
`common/` and the freestanding include/runtime directories. Formatting
stops on sink failure. Application-private editor/parser state belongs to
its own writable backing; no privileged command parser handles its input.

Kernel-private headers and another application's private implementation are
outside an application's source manifest. Include the public API, preserve
capability objects until explicit close/cancellation and reacquire resources
for a new instance. See [image builds](userspace-images.md),
[IPC](ipc.md) and [MIDI ownership](midi-resources.md).
