# Process ownership and execution

`src/process_limits.h` configures a bounded process pool, normally four.
Every admitted process owns one allocator-backed address space and a saved
exception frame. Image catalogue capacity and domain resource pools have
independent bounds. No slot has inherent image identity or authority.

## Creation and mappings

Trusted code selects a canonical catalogue entry and calls
`el0_context_create_application`. Creation targets an EMPTY slot, prepares
private storage and frame, registers a validated hierarchy and attaches its
factory owner before publishing a live STAGED application. Failures leave
output unchanged and roll back proven acquisitions. An invariant failure retains quarantined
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

`el0_context_launch(process)` changes an exact live ordinary APPLICATION from
STAGED to READY. It validates factory ownership, private mappings, initial
frame, idle root, watchdog/IRQ prerequisites and absence of transitions,
claims or scoped factory borrows. It executes no instruction, changes no
frame/private memory, allocates nothing and grants no authority. Duplicate,
stale, terminated or diagnostic-workload launches reject. Grant and terminal
requirements belong to the caller's policy, not this mechanism.

`syscall_resume(process)` enters an eligible exact process and dispatches
its applicable copied syscall after return. Root selection checks the
process/factory association and hardware root. Stack probes verify the real
owner and occupied peers. The saved x0-x30, SP, PSTATE and trusted kernel
continuation are independent for each instance.

STAGED, READY/YIELDED, RUNNING, pending SYSCALL, EXITED/FAULTED and quarantined states
are distinct. A retained syscall claim prevents conflicting entry or
management. The context owner preserves original trap/watchdog evidence and
restores the idle kernel root before ordinary foreground policy resumes.
Creation and execution require the established quiescent/idle contracts.

STAGED owns its factory space and may receive trusted administrative grants
and terminal handover through `el0_context_preparation_ready`. It cannot
resume, select an execution root or acquire a syscall claim. Foreground
user-memory copies intentionally remain unavailable until READY; trusted
inspection/initialization uses scoped authoritative space views. Launch
does not repeat factory initialization. `el0_context_owned_live` validates
live exact ownership/topology independently of copy or execution readiness;
temporary copy ineligibility does not revoke grants. Invalid ownership or
owned topology fails closed.

The independently linked diagnostic C image is an ordinary APPLICATION and
requires launch, including in development firmware. Dedicated architectural
DIAGNOSTIC workloads instead use trusted frames and zero-data creation,
publish READY directly and cannot use application launch or administrative
grants. Their fixed explicit execution contract is unchanged.

Independent live instance-bound grants control terminal use, observation,
USB/MIDI policy and provisioning, USB hardware requests, MSI, IRQ and audit
control. Image selection or slot selection supplies none of those grants.
Ordinary console commands observe processes; they do not launch or control
other processes. `application list`, `application status NAME`,
`process list` and `process status SLOT` expose copied current observations.
STAGED uses explicit wire value 9; existing process wire values are unchanged.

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
