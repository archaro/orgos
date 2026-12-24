# Authorized subsystem policy

Three independent live-instance permissions control current-boot policy:
USB automatic enumeration, MIDI automatic attachment, and continuous MSI
servicing. Terminal ownership, observation permission, IRQ test control and
mapping audit control do not confer any of these permissions. A numeric
context slot, application image or old instance cannot authorize a call.

Trusted boot policy independently requires USB, MIDI and MSI authorities,
alongside observation, IRQ, audit, USB hardware and MIDI provisioning
permissions. The default protected console receives all eight before its
first entry. Required failure stops admission, without a partially
authorized console or privileged recovery shell.

Grants bind to the admitted READY/YIELDED APPLICATION instance under the
existing quiescent grant mechanism. They cannot replace a live peer's
association. Failed launch cleans up only the new admission's grants;
terminal handover failure revokes its grants through native termination. No
policy setter runs
as part of granting permission or admitting the console.

Termination, reset and replacement revoke authority through the
application-independent resource owner. Established policy remains owned
by the subsystem: normal exit, contained fault, watchdog termination,
trusted termination, reset and replacement do not restore earlier policy.
There is no persistent storage across reboot. Existing subsystem safety
mechanisms can still disable effective operation after hardware faults.

## Owner mechanisms and execution

`usb_auto_enum_set_enabled` changes the enabled flag. Every enable,
including repeated enable, sets global reconsideration pending and clears
the next-check deadline. Disable changes only enabled: it retains pending
state, connection/request epochs, devices and continuing work. Neither
operation enumerates, disconnects, cancels transfers or reclaims DMA.
The normal foreground owner later considers admission.

`midi_auto_set_enabled` changes only the enabled flag. Repeated requests
establish the same policy without additional attachment or release.
Existing per-generation admission/retry records and input/output owners
remain intact. Enable permits ordinary foreground attachment; it does not
prove attachment. Disable does not prohibit explicit logical port opening.
The logical-port implementation does not consult this automatic policy.
No input/output queue, pending ABORT, claim or loss total is cleared.

`usb_msi_mode_set` remains the sole MSI transition mechanism. The IPC does
not duplicate register configuration or redesign routing. Enable rejects
an already enabled mode or unavailable USB service without reconfiguration.
Otherwise it prepares the masked host receiver, prepares the disabled GIC
route, programs the endpoint message, enables PCI MSI, then enables xHCI
interrupt generation. Its existing handshake performs at most 32 passes
of `xhci_service(8)` and host inspection/acknowledgement/unmasking. The GIC
route becomes live last. This can route up to 256 already available events
to their registered owners; it is more than a scalar configuration write.

The audited call path performs bounded MMIO/configuration/cache operations
and bounded event routing. It contains no intentional delay, hardware wait,
synchronous transfer submission, application callback or requirement for
an unclaimed EL0 execution regime. It does not recursively call the full
USB/MIDI foreground loop. Kernel/DMA access uses the existing trusted high
aliases. It can therefore execute under the existing owned APPLICATION
claim with idle kernel mappings restored. Actual latency and interrupt
continuity still require physical validation; the EL0 execution watchdog
is not an EL1 service-time bound.

Disable stops xHCI generation first, disables PCI MSI, closes/clears the
GIC route and quiesces the host receiver. Verification checks xHCI/PCI
results, disabled and nonpending GIC state, disabled PCI MSI and zero host
pending bits. Failed verification sets retained disarm-failed evidence and
stops USB service; polling must not be claimed safe in that state.
Repeated disable when the software mode is already disabled performs no
new hardware verification. Its legacy Boolean return can be true despite
retained failed-disarm evidence; the IPC explicitly reports uncertainty.

Enable failure stages 10..12 retain preparation failure evidence; later
failures use the existing disarm path. Stages 13..19 describe PCI enable,
xHCI enable, host inspection, event service, unexpected vector, quiesce
verification and handshake exhaustion respectively. Some early failures
may leave partial configuration. A failed result is not a rollback claim.
Existing mode, fault and disarm observations remain authoritative.

## Wire contracts

Existing endpoint assignments, full-width selectors, controlled copies
and 256-byte transport limits remain unchanged. Endpoint 4 operations 0
and 1 retain their exact ABI and authorization:

- Operation 0: empty request, exact 20-byte automatic enumeration status.
- Operation 1: one canonical Boolean byte, empty successful reply;
  the existing USB policy grant is required.

See [IPC](ipc.md#usb-automatic-enumeration-status) for their field offsets
and error precedence. USB policy clients are unchanged.

Every new reply begins with little-endian u32 result at offset 0 and
reserved zero u32 at offset 4. PRESENT/AVAILABLE is 0; UNAVAILABLE is 1.
Each following field occupies an explicitly encoded little-endian u64 at
8 + 8*N. Booleans are exactly 0 or 1. Information fields are zero when
unavailable; no native structure, pointer, token or enum is copied.

New SET requests are exactly eight bytes: u32 enabled (0 or 1), u32 zero.
Status/detail requests have zero length. Errors publish zero reply bytes.
Caller eligibility and operation recognition precede applicable authority,
exact request/reserved validation, reply capacity and owner execution.
Denied, malformed and short-capacity calls do not invoke a setter.
Unknown or high-bit operations return ENOSYS, ineligible/ungranted callers
return EACCES, malformed requests return EINVAL, and insufficient capacity
returns ENOBUFS. The unchanged transport supplies its existing copy/size
and endpoint errors. Transport success is distinct from service outcome.

### MIDI endpoint 7

| Operation | Request | Reply | Authority |
|---|---:|---:|---|
| 5 AUTO_STATUS | 0 | 120 | Public eligible APPLICATION |
| 6 SET_AUTO_ENABLED | 8 | 24 | MIDI attachment policy |
| 7 AUTO_DETAIL | 0 | 16 | Low-level memory observation |

AUTO_STATUS fields, in order:

```text
enabled, attempts, input_started, input_skipped, input_failed,
output_started, output_skipped, output_failed, input_retries,
output_retries, input_terminal, output_terminal, input_pending,
output_pending
```

Enabled is Boolean. Counters are u32; each pending count is 0..4. These are
aggregate admission statistics, not device-wide queue/ownership records.
Counts do not prove external MIDI delivery. AUTO_DETAIL contains only
last_generation (u32); zero means no recorded generation. The detailed
per-device observations from operations 0..4 remain restricted and
unchanged. The new policy grant does not grant their observation rights.

SET_AUTO_ENABLED fields are enabled (Boolean echo of accepted policy) and
owner_us (u64). AVAILABLE means the scalar policy was accepted, not that a
device attached. UNAVAILABLE makes no policy change. Existing owners and
explicit opens remain independent.

### System endpoint 6

Operation 38 SET_MSI_MODE requires the independent MSI service grant,
exact eight-byte SET request, and an 88-byte reply. Existing MSI observation
operations 32..37 and their disclosure contracts are unchanged.

Fields, in order:

```text
outcome, requested, mechanism_succeeded, enabled, faulted,
disarm_failed, usb_available, was_enabled, fault_stage, owner_us
```

All state/request/success fields are Boolean; fault_stage is u32;
owner_us is u64. Outcome codes are:

| Code | Meaning |
|---:|---|
| 0 | Enabled: owner succeeded and enabled state established |
| 1 | Disabled: transition from enabled, disarming verified |
| 2 | Already disabled: owner returned success, no new verification |
| 3 | Rejected: repeated enable or unavailable USB precondition |
| 4 | Configuration failed: no rollback or safe polling promise |
| 5 | Uncertain: retained disarm-failed evidence, even on no-op success |

UNAVAILABLE means the initial mode snapshot was unavailable and no setter
ran. AVAILABLE means a transition result is encoded, including rejection
or failure. The Boolean mechanism_succeeded preserves the owner's return;
it does not replace the outcome, mode state or disarm evidence. In
particular, code 2 does not establish verified polling, and code 5 must
never be presented as successful disable. USB availability is reported
separately from configured MSI enabled state.

Owner timing measures only the direct authoritative setter call between
timer reads inside the trusted handler. It excludes authorization,
request decoding, surrounding snapshots, reply encoding/copying, EL0
formatting and UART. Zero microseconds is possible at timer resolution.
These samples are operational observations, not worst-case bounds.

## Public clients and commands

`<orgos/midi.h>` provides `orgos_midi_get_auto_status`,
`orgos_midi_set_auto_enabled` and `orgos_midi_get_auto_detail`.
`<orgos/system.h>` provides `orgos_system_set_msi_mode`. Existing USB
clients remain unchanged. All are terminal-independent typed clients.
They validate exact reply lengths, error shapes, reserved zeroes,
canonical Booleans, field bounds, request echoes and outcome consistency.
Call status, malformed-reply indication, availability and MSI outcome
remain separate. A copy or output error does not imply rollback; clients
and command handlers never retry an accepted mutation automatically.

EL0 commands are:

```text
usb auto [status|on|off]
midi auto [status|on|off]
midi auto detail
pci msi mode
pci msi mode on
pci msi mode off
```

Commands validate the entire argument list before issuing mutation. They
report policy acceptance without claiming device attachment/enumeration.
MSI output names its actual outcome, effective flags, retained fault stage
and owner-operation timing. A checked formatting/terminal failure ends
presentation without undoing successful policy changes.

Console firmware compiles out the corresponding EL1 mutation branches.
It retains live `usb auto ports`, manual enumeration/recovery, live hub and
lifecycle-port inspection, physical MSI delivery/rearming diagnostics,
transport/DMA/fault tests and logical MIDI provisioning/I/O diagnostics.

Diagnostic firmware temporarily retains EL1 USB/MIDI policy controls and
MSI mode controls: it has no interactive EL0 console to establish their
exclusive-test preconditions. The disabled MSI message also distinguishes
new verified disarming from an already-disabled state or retained
uncertainty. These duplicate controls belong to diagnostic isolation and
recovery-interpreter retirement; they do not authorize application IPC or
create separate firmware selections. Source modules and build identity
dependencies ensure profile switching rebuilds their actual consumers.

## Verification limits

Run `python3 -B tools/policy_test.py` after building the console profile.
Fixed native procedures exercise real owner setters, MSI ordering and
fault stages, handshake exhaustion, retained uncertainty, authority,
protocol/client validation, trusted launch cleanup and EL0 rendering.
The existing lifetime fixture exercises the additional grants through
real context exit/fault/watchdog/reset/replacement and resource revocation,
with modeled architecture and policy hardware edges. These results do not
establish physical interrupt delivery, MIDI continuity or AArch64 clients.
See [target acceptance](testing.md#automatic-console-acceptance).

USB hardware administration is a further independent `usb-hardware` grant.
It permits [deferred USB requests](usb-hardware-requests.md), without
conferring automatic-enumeration, MIDI attachment, MSI, IRQ or audit control.
Those policy grants do not authorize hardware requests. Request revocation
cancels unstarted work; established subsystem policies still persist.

The separate `midi-provision` grant authorizes logical definition mutation
and restricted shared transition dequeue. It is independent of attachment
policy, hardware administration and observation grants. Ordinary definition
discovery and opening need no admin grant; provisioning does not confer
another instance's resource ownership. See [MIDI resources](midi-resources.md).
