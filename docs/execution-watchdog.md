# Execution watchdog and evidence

Every ordinary APPLICATION entry uses the architectural physical timer
watchdog. The configured budget is in `src/execution_watchdog.h`. IRQ entry
captures the original execution owner, exact process instance, entry and
machine/frame state before redirection to the trusted kernel continuation.
Policy handles the expiry after return, records timeout termination and
revokes authority through normal instance lifetime.

Arming/disarming is exact-entry aware. A stale timer IRQ cannot terminate a
replacement process. Normal return restores and validates the trusted
continuation and idle root. The watchdog does not schedule another process,
provide resumable preemption or bound synchronous EL1 driver execution.

## Retained observations

IRQ observations retain separate EL1 and lower-EL paths. Fault and timeout
records distinguish original state from returned kernel state. Capture
copies process/image attribution, root/private extents, instruction/stack
mapping inspections, frame and machine values. Finalization records the
trusted return. Invalid user PC/SP is evidence of user state, not by itself
a kernel invariant failure. Unavailable inspection has no invented mapping.

Records remain attributable after destruction and physical reuse. Reading
captured evidence does not inspect retired tables, rerun a live audit or
pin old allocations. Capture/finalization does not replace the live mapping
and hardware ownership checks used for execution and release.

`irq` shows counters and retained records. `irq arm`, `irq clear` and
`irq status` use independent exact-instance control authority and deferred
requests; wait for COMPLETED before relying on an ARM/CLEAR operation.
`process status SLOT` and `supervisor previous` show applicable evidence.
Authorized paged clients can obtain full retained frames through system
IPC. Multipart reads bind exact instance/entry or IRQ capture token; discard
a partial read on STALE.

Definitions: [watchdog](../src/execution_watchdog.h),
[evidence](../src/execution_evidence.h), [IRQ observer](../src/kernel_status.c)
and [paged codec](../src/ipc_execution_evidence.c).
