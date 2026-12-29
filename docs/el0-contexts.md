# Process ownership and execution

`src/process_limits.h` configures a bounded process pool, normally four.
Every admitted process owns one allocator-backed address space and a saved
exception frame. Image catalogue capacity and domain resource pools have
independent bounds. No slot has inherent image identity or authority.

## Creation and mappings

Trusted code selects a canonical catalogue entry and calls
`el0_context_create_application`. Creation targets an EMPTY slot, prepares
private storage and frame, registers a validated hierarchy and attaches its
factory owner before publishing a process. Failures leave output unchanged
and roll back proven acquisitions. An invariant failure retains quarantined
storage rather than falsely reporting an EMPTY reusable owner.

A process retains exact `{slot, instance}` identity. Factory references use
a separate generation, and scoped unattached borrows use another token.
Nonzero identities never wrap into reuse. Capture an exact reference once
for a delayed trusted action; do not recapture a slot to authorize it.

Each ordinary process allocates ten pages: four writable, one stack and
five tables. Initialized data is copied from the image template, with BSS,
unused writable storage and stack cleared. The factory's acquisition ledger
is the authority for physical ownership. Public descriptions and retained
observations are not allocation capabilities.

## Explicit execution

`syscall_resume(process)` enters an eligible exact process and dispatches
its applicable copied syscall after return. Root selection checks the
process/factory association and hardware root. Stack probes verify the real
owner and occupied peers. The saved x0-x30, SP, PSTATE and trusted kernel
continuation are independent for each instance.

READY/YIELDED, RUNNING, pending SYSCALL, EXITED/FAULTED and quarantined states
are distinct. A retained syscall claim prevents conflicting entry or
management. The context owner preserves original trap/watchdog evidence and
restores the idle kernel root before ordinary foreground policy resumes.
Creation and execution require the established quiescent/idle contracts.

Independent live instance-bound grants control terminal use, observation,
USB/MIDI policy and provisioning, USB hardware requests, MSI, IRQ and audit
control. Image selection or slot selection supplies none of those grants.
Ordinary console commands observe processes; they do not launch or control
other processes. `application list`, `application status NAME`,
`process list` and `process status SLOT` expose copied current observations.

## Reusing the interfaces

The native management interface is in [el0_context.h](../src/el0_context.h).
Factory ownership is in [user_space_factory.h](../src/user_space_factory.h),
with private attachment in [process_space.h](../src/process_space.h).
Descriptors borrowed from those owners are scoped trusted views, not
mutable frames or application authority.

Termination, resource reconciliation and destruction are separate operations;
see [instance lifetime](instance-lifetime.md). Consumers must preserve exact
identity, finalized evidence, claim exclusion and release gates. The current
implementation is serial and foreground-only; these interfaces supply no
scheduling policy or reentrancy guarantee.
