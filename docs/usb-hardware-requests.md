# USB hardware ownership and requests

The supported path is the Pi 4 VL805 controller, established internal USB
2.0 hub and supported USB-MIDI descriptor/endpoint format. Root ports, hub
ports, connection epochs, managed-record incarnations, device generations
and controller slots are different identities. Reconnect must retire old
ownership before a slot or record can be reused. The driver does not assume
general SuperSpeed or arbitrary device compatibility.

## Native transport

One persistent controller command operation and one EP0 operation per
device use typed start/poll/reap interfaces. Submission copies command/setup
inputs and retains no caller stack pointer. OK means submitted, not
completed. EP0 retains copied completion data up to 256 bytes. Exact
nonzero boot-unique references prevent stale or recycled-slot access.

The single foreground dispatcher drains bounded event batches and delivers
events to registered exact waiters. Polling advances bounded completion or
deadline state without waiting or draining events. Unacknowledged results
block another operation on that owner. Pending and uncertain results cannot
be reaped. Reap acknowledges a copied result; it does not free DMA.

Timeout/controller/event failure retains unresolved waiter and DMA
ownership. A matching late completion can release its original waiter but
preserves failure; it neither retries nor advances a producer. Uncertain
EP0 data is not copied as a successful result. Stop Endpoint and Disable
Slot require their native verification before cleanup/recycle.

Boot, enumeration, hub maintenance and lifecycle currently use blocking
adapters over this same engine. Commands/control transfers can each wait
up to one second. Hub debounce/reset and startup settling also wait in EL1.
A selection budget of one owner operation per pass is not a time bound on
that pass. The EL0 watchdog does not bound these waits.

## Retained application requests

USB endpoint 4 separates bounded request adoption from hardware execution.
Four retained records correspond to downstream ports 1..4, with at most one
queued/running request per port. Operations are enumeration, recovery,
hub refresh and generation-qualified lifecycle refresh. The independent
live `usb-hardware` grant authorizes submission and owned inspection/ACK;
observation authority can inspect records but cannot adopt or acknowledge
another instance's work.

Requests pin exact requester, root/hub, epoch, record incarnation and
generation as applicable. Foreground execution revalidates that association,
idle root, quiescence and domain admission. It does not silently retarget a
changed connection. Automatic enumeration and explicit requests share the
same native enumeration owner and recorded-attempt rules.

States are QUEUED, RUNNING, COMPLETE, FAILED, STALE and CANCELLED. IDs are
nonzero and unique for the boot. Acknowledgement changes retained evidence,
not hardware ownership. Recovery completion means the submission gate was
closed and lifecycle armed; teardown can still be continuing or blocked.
Grant revocation cancels queued work; running hardware remains USB-owned
through safe completion/retirement or quarantine. Request records retain
copied identities, not application buffers or private allocation pins.

## Console operation

```text
usb devices
usb state
usb events
usb topology
usb resources
usb transfers
usb auto status
usb auto on
usb auto off
usb enumerate port 3
usb requests
usb request status P R
usb request timing P R
usb request ack P R
```

P is the returned port and R its request ID. `usb hubports` submits four
independent refreshes; `usb hubports cached` reads retained observations.
`usb lifecycle port G` refreshes the original generation's port state.
`usb recover G` requests eligible recovery; inspect its retained result and
continuing lifecycle rather than treating submission as cleanup.

Passive observations never enumerate, refresh hardware, drain events or
reconcile transfers. Request timing separates adoption, admission delay,
owner duration and first terminal inspection. Its maximum ordinary MIDI
service gap is boot-global and does not measure permanent unavailability.
Nested measurements are not additive or guarantees of future latency.

Contracts: [USB clients](../userspace/include/orgos/usb.h),
[requests](../src/usb_requests.h), [commands](../src/xhci.h),
[transfers](../src/xhci_transfer.h) and [lifecycle](../src/usb_lifecycle.h).
