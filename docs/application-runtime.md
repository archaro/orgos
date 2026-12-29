# Application C runtime

Ordinary applications define `int main(void)` and use freestanding GNU17
headers from `userspace/include/`. Startup initializes the application
runtime, calls main and passes its signed result to `orgos_exit`. There are
no startup arguments, heap, filesystem or hosted libc. A returned EXIT
triggers a defensive fault rather than continuing an invalid application.

Public interfaces are under `userspace/include/orgos/`:

| Header | Interface |
| --- | --- |
| runtime.h, syscall.h | Status, NOP, context identity, EXIT |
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

Shared memory, string, formatting and numeric parsing support lives in
`common/` and the freestanding include/runtime directories. Formatting
stops on sink failure. Application-private editor/parser state belongs to
its own writable backing; no privileged command parser handles its input.

Kernel-private headers and another application's private implementation are
outside an application's source manifest. Include the public API, preserve
capability objects until explicit close/cancellation and reacquire resources
for a new instance. See [image builds](userspace-images.md),
[IPC](ipc.md) and [MIDI ownership](midi-resources.md).
