# System calls and copied IPC

AArch64 applications invoke `svc #0` with operation in x8 and arguments
in x0-x5. Return x0 is signed status, x1 is unsigned result, zero on error.
x2-x30, SP_EL0 and saved PSTATE are preserved. Operations are NOP,
GET_CONTEXT_ID, IPC_CALL, EXIT, SLEEP_UNTIL and WAIT. EXIT takes canonical signed int32 status
in x0 with remaining arguments zero and never returns normally.

SLEEP_UNTIL (operation 4) takes an absolute uptime deadline in x0 and requires
x1-x5 zero. It is APPLICATION-only. The process owner either completes it
immediately or publishes a scalar timed wait and releases the synchronous
claim. Later foreground wakeup supplies x0=OK/x1=0 without creating a claim
or entering EL0. See [runtime deadline rules](application-runtime.md).

WAIT (operation 5), also APPLICATION-only, takes selected flags in x0, one exact
MIDI resource in x1 and optional absolute uptime deadline in x2; x3-x5 must be
zero. It uses the same claim-free blocking/completion path. x1 returns the
readiness/failure mask on success. Enrolment validates current authority under
the real claim; trusted reconciliation checks retained exact association without
impersonating the application. No pointer to the public wait structure crosses
the syscall boundary. Copied IPC itself remains synchronous.

The exact ABI is [syscall_abi.h](../src/syscall_abi.h).
`syscall.c` dispatches under a live exact APPLICATION claim after restoring
the idle root. Pending claims prevent conflicting execution/destruction.
Trusted architectural fixtures have separate admission and trap contracts.

## Copied transport

`orgos_ipc_call` supplies endpoint, operation, request address/length and
reply address/capacity. Request and reply are each bounded to 256 bytes.
Zero lengths use canonical zero addresses. Complete advertised ranges and
permissions are checked before effects. Requests are copied to bounded
kernel staging before the handler; replies are copied back afterward.
Overlapping user buffers therefore do not alias live handler storage.

Input may already be consumed or output accepted before a later reply copy
fails. Such a failure is not rollback and does not authorize replay.
Handlers retain no application pointers or borrowed stack buffers. Typed
clients validate lengths, selectors, flags, reserved fields and attribution
before publishing a result. A valid service error differs from malformed
transport/reply data. Check call status before service result or payload.

Static endpoints are echo (1), raw console (2), time (3), USB (4), memory
(5), system (6) and MIDI (7). They execute as EL1 handlers in the serial
foreground; there is no asynchronous IPC queue or EL0 service process.
Exact operation enums/encodings are defined by `src/*_abi.h` and the public
headers in `userspace/include/orgos/`.

## Raw console endpoint

READ and WRITE are bounded nonblocking operations with independent terminal
authority. READ may succeed with zero bytes; WRITE may accept a prefix or
zero bytes. Return to foreground service opportunities between retries.
Handlers never wait for input or FIFO space. A completed instance cannot
continue reading input intended for its replacement.

Terminal ownership moves through kernel, grant-pending, application and
reclaim-pending states. Exact-instance revocation and receive epochs isolate
old buffered input before new admission. Trusted boot/fault/panic output
uses its own kernel path. Neither firmware exposes a privileged editor.

## Services and authority

Time exposes monotonic uptime. Memory provides inventory, allocator and
mapping observations. System provides architectural, IRQ, watchdog,
process/catalogue and supervision observations plus narrow independent
controls. USB exposes cached/live observations, policy and retained hardware
requests. MIDI provides definitions, owned resources, I/O and policy.
Observation does not imply permission to mutate a subsystem.

Public clients: [runtime](application-runtime.md),
[USB requests](usb-hardware-requests.md) and [MIDI](midi-resources.md).
The source boundaries are [transport](../src/ipc.c),
[endpoints](../src/ipc_endpoints.c), [syscalls](../src/syscall.c) and
[user copies](../src/user_memory.c).
