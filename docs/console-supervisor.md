# Automatic console supervision

`BOOT=console` admits a canonical console image in the first eligible empty
slot after initialization. Full, retained terminated and quarantined slots
are ineligible. The supervisor uses ordinary process creation, exact
references, grants, termination/reclamation and destruction. It does not
supply another process owner or a privileged recovery interpreter.

Each fresh instance is initially STAGED and requires the eight independent grants in
`src/console_boot_policy.h`: USB policy, memory/hardware observation, IRQ
control, audit control, MIDI policy, MSI control, USB hardware requests and
MIDI provisioning. Required/assigned masks are normally 255/255. Grants and
terminal handover occur while STAGED. After completed handover the supervisor
rechecks exact terminal ownership and all eight actual grant owners before
explicit launch and ordinary scheduling. The assigned mask is historical evidence,
never authority. Launch does not count as execution: running time is published
only after an actual entry. A required failure or failed launch terminates
only the exact candidate and stops automatic recovery.

Trusted preparation selects SUPERVISED execution: normal quantum preemption is
healthy and preserves terminal/grant ownership. The cumulative fatal budget
survives preemption and resets only on a timely qualifying syscall trap. A
nontrapping console fixture therefore reaches normal watchdog recovery after
multiple quanta. First-entry time remains tied to the first actual entry, not
each later resumption. Ordinary CPU peers remain independently eligible.

Phases are START, GRANT, EXECUTE, RECLAIM, PACE and DEGRADED, with IDLE when
automatic startup is disabled. Successful launch changes GRANT to EXECUTE once;
READY/YIELDED consoles may await the ordinary round-robin scheduler without
priority or a reserved slot. Supervision never enters EL0. The generic dispatch
result records first actual entry and permits immediate outcome observation,
before unrelated foreground work. Refused entry records no running interval;
failure/degradation terminates the exact owned instance so it cannot keep running.
Other eligible applications progress through console absence and recovery.
BLOCKED is also healthy in EXECUTE: a sleeping instance keeps its terminal and
grants and is not subject to the preparation/handover timeout. Waking does not
reset its first-entry time. Production console reads remain nonblocking; between
input/presentation cycles it uses claim-free readiness waits.
Reclamation must complete before destruction;
replacement waits at least 250 ms after safe destruction. No instance-owned
MIDI opens, sessions, verifier or generator state is inherited. Global
USB/MIDI policy and logical definitions may persist.

`exit` and Ctrl-D complete with signed status zero; `restart` completes
with status 64. Other nonzero completions, faults and watchdog termination
are unexpected. Three unexpected terminations in a rolling ten-second
window stop recovery on the third event. Three consecutive runs shorter
than one second independently stop an immediate completion loop. Handovers
and cleanup have five-second deadlines; expiry retains ownership/evidence
and does not force release or resume admission after late cleanup.

DEGRADED leaves normal subsystem servicing active, retains the latest
outcome and emits bounded trusted output. There is no recovery editor.
`supervisor status` reports phase, identities, grants and counters;
`supervisor previous` shows the last signed completion and applicable
fault/timeout evidence. Retention holds one outcome, not an archive.

The mechanism is [console_session.c](../src/console_session.c).
Normal commands and MIDI resource reacquisition are described in
[console operation](console.md) and [MIDI resources](midi-resources.md).
