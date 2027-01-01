# Instance lifetime and reclamation

A live exact process may complete through EXIT, fault, execution timeout
or trusted termination. Termination records the reason and immediately
revokes matching administrative grants, resource use and terminal authority.
It does not itself free the address space or establish hardware quiescence.

BLOCKED is a live execution state, independent of reclamation status BLOCKED.
Sleeping retains exact ownership and resources. Terminating a sleeper clears
its active wait before revocation; destruction/reuse cannot inherit that wait.

Trusted termination also accepts a never-entered STAGED application. Its
initial frame is retained, matching grants are revoked immediately and a
pending terminal receive epoch still blocks destruction. No trap, completion,
fault or timeout evidence is fabricated for a process that never ran.

`instance_resources` explicitly coordinates domain owners. Revocation is
idempotent for the exact `{slot, instance}`. Bounded foreground steps then
advance native cleanup. Status is COMPLETE, PENDING or BLOCKED. Pending
terminal receive epochs, MIDI closes or SysEx cancellation prevent reuse.
An old instance's revocation never revokes a replacement's grant.

`el0_context_destroy` requires the same terminated owner, COMPLETE native
reclamation, finalized captured evidence, idle root and no conflicting
execution/claim. Factory attachment persists until safe release succeeds.
Root registration is withdrawn and translations invalidated before pages
return to the allocator. Successful destruction clears the process slot.
A failed invariant retains the process/evidence and quarantines uncertain
allocations; there is no reset operation that bypasses this decision.

Copied IRQ/fault/timeout and supervisor evidence can outlive destruction.
It contains original attribution and mapping observations as values; it
never authorizes reuse or requires the old physical root to remain owned.
A reused PA does not change the identity of an older observation.

The factory accounting categories live, retained terminated, quarantined
and unadmitted are disjoint and sum to factory-owned pages. An ordinary
process holds ten pages until successful destruction. Incomplete rollback
can retain a smaller actual ledger. Fixed metadata is already in the kernel
reservation, and historical copied values own no private pages.

Sources: [lifetime](../src/el0_context.c),
[resource coordination](../src/instance_resources.c),
[factory](../src/user_space_factory.c) and
[root release](../src/kernel_roots.c).
