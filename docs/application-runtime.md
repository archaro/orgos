# Application C runtime

Ordinary applications define `int main(void)` and use freestanding GNU17
headers from `userspace/include/`. Startup initializes the application
runtime, calls main and passes its signed result to `orgos_exit`. There are
no startup arguments, heap, filesystem or hosted libc. A returned EXIT
triggers a defensive fault rather than continuing an invalid application.

Public interfaces are under `userspace/include/orgos/`:

| Header | Interface |
| --- | --- |
| runtime.h, syscall.h | Status, NOP/yield, timed sleep, context identity, EXIT |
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
rather than wrapping. These calls do not provide input or MIDI readiness waits;
the production console continues polling.

Shared memory, string, formatting and numeric parsing support lives in
`common/` and the freestanding include/runtime directories. Formatting
stops on sink failure. Application-private editor/parser state belongs to
its own writable backing; no privileged command parser handles its input.

Kernel-private headers and another application's private implementation are
outside an application's source manifest. Include the public API, preserve
capability objects until explicit close/cancellation and reacquire resources
for a new instance. See [image builds](userspace-images.md),
[IPC](ipc.md) and [MIDI ownership](midi-resources.md).
