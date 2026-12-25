# USB and lower MIDI observations

USB endpoint 4 extends automatic enumeration status (operation 0) and the
independently authorized policy change (operation 1). MIDI endpoint 7
operations 0..4 contain device-wide observations;
[subsystem policy](subsystem-policy.md) specifies its policy extensions.
The public clients are declared in
`<orgos/usb.h>` and `<orgos/midi.h>`. Named `orgos_usb_get_*` and
`orgos_midi_get_*` calls return a call status, a separate observation
result and a typed information record. They do not format or print. The
service boundary is synchronous, bounded and foreground-only. Each
successful call describes one serialized observation. Several calls do not
form an atomic snapshot. Command parsing, traversal and presentation run in
the EL0 console. These services cannot refresh a hub, enumerate, recover,
submit, acknowledge, reap or consume traffic.

## Encoding and failure rules

Selectors remain full-width unsigned 64-bit values. Every new reply starts
with a little-endian u32 observation result at byte 0 and reserved zero u32
at byte 4. Fields listed below follow at byte 8 in the stated order, each
encoded as a little-endian u64. All fields occupy eight bytes even when
their permitted range is narrower. Booleans are exactly 0 or 1. No native
structure or enum representation is copied. Maximum reply length is 192
bytes; transport request/reply limits remain 256 bytes. Results are
PRESENT=0, UNAVAILABLE=1, END=2, STALE=3, ABSENT=4, FUTURE=5 and LOST=6.
PRESENT contains the listed fields. Every other result has the same exact
operation reply length and zero information fields. END is the inventory
bound; ABSENT is a hole or unavailable service attachment within an
inventory. A failed enumeration is PRESENT with its own nonzero subsystem
result, not ABSENT or successful discovery. All calls require the
established live APPLICATION instance and owned SYSCALL claim. Restricted
operations additionally require the existing instance-bound memory-observe
grant. Terminal ownership and image identity confer no authority. USB
policy authority remains independent. Denial publishes no reply bytes or
restricted detail. Validation order is caller eligibility, operation
recognition, restricted authority, exact request shape/reserved fields,
reply capacity, argument bounds and identity, observation, field
validation, then publication. Unknown or high-bit operations return ENOSYS;
malformed shapes, reserved fields, zero identities and out-of-range indices
return EINVAL; insufficient reply capacity returns ENOBUFS. Errors return
zero reply length. The unchanged transport supplies its existing endpoint,
size, copy and claim errors. Clients reject unknown statuses, nonempty
error replies, wrong lengths, invalid result codes, nonzero reserved
fields, noncanonical booleans, out-of-range scalars, identity mismatches
and nonzero invalid information. `call.bad_reply` distinguishes malformed
replies from a real EINVAL service result. No information is published by
the client on failure.

Request forms (exact lengths):

| Form | Bytes | Encoding |
|---|---:|---|
| none | 0 | No buffer |
| index | 8 | u32 index, u32 zero |
| record | 16 | u32 index, u32 zero, u64 incarnation |
| generation | 8 | nonzero u32 generation, u32 zero |
| sequence | 8 | nonzero u64 sequence |
| cable | 16 | nonzero u32 generation, u32 cable, u64 zero |

Managed indices 0..3 are records, 4 returns END, larger values are invalid.
An unused managed index returns ABSENT, so traversal continues through
holes. Record-qualified requests require index 0..3 and a nonzero
incarnation. Protocol indices 0..64 bound the driver capability-chain walk;
the first missing protocol returns END. Root ports use zero-based indices
up to MaxPorts, with MaxPorts returning END. Cached hub/admission indices
are 0..3, describing hub ports 1..4. Cables are 0..15; a supported index
beyond the attachment cable count returns ABSENT. A missing nonzero
generation or mismatched record incarnation returns STALE. A missing
attachment/retained notification returns ABSENT. Missing controller,
resource or lifecycle information returns UNAVAILABLE. Sequence requests
return PRESENT, FUTURE or LOST; zero is invalid.

## Operation inventory and disclosure

Operation 0 retains its exact 20-byte automatic-enumeration status ABI,
including canonical enabled/pending/last-valid bytes, reserved byte and
four u32 counters/result. Operation 1 retains its exact one-byte canonical
boolean request, empty successful reply and USB-policy grant. See
[IPC](ipc.md#usb-automatic-enumeration-status) for both original contracts.
In the following tables P means public to an eligible application; R means
memory-observe is required. "Live" denotes existing scalar getters or read-
only controller MMIO/configuration reads. "Retained" means stored service
evidence; "cached" means an observation captured by an existing owner
operation, with no refresh initiated by the query.

### USB endpoint 4

| Op | Name | Grant | Request | Reply bytes | Source kind |
|---:|---|---|---|---:|---|
| 2 | controller | P | none | 88 | live |
| 3 | controller_raw | R | none | 88 | live |
| 4 | events | P | none | 160 | live |
| 5 | event_raw | R | none | 64 | retained |
| 6 | protocol | P | index | 72 | live |
| 7 | root_port | P | index | 136 | live |
| 8 | root_port_raw | R | index | 32 | live |
| 9 | device | P | index | 120 | live |
| 10 | enumeration | R | record | 184 | retained |
| 11 | enumeration_midi | R | record | 128 | retained |
| 12 | hub_notification | R | none | 80 | retained |
| 13 | hub_cached | R | index | 64 | cached |
| 14 | history | P | none | 112 | retained |
| 15 | history_record | R | sequence | 56 | retained |
| 16 | resources | P | none | 128 | live |
| 17 | resource_detail | R | none | 80 | live |
| 18 | transfers | R | generation | 192 | live |
| 19 | midi_in_transport | R | generation | 112 | live |
| 20 | auto_ports | R | none | 112 | cached |
| 21 | auto_port | R | index | 104 | cached |
| 22 | recovery | R | generation | 80 | live |
| 23 | lifecycle | R | generation | 176 | retained |
| 24 | hub_topology | P | none | 56 | retained |

Fields in wire order; `:N` means inclusive maximum N. Unmarked fields
permit the full unsigned 64-bit range; `:u32` permits 0..2^32-1.

**2 controller:** version (65535), max_slots (255), max_interrupters
(65535), max_ports (255), capability_bytes (255), memory_decode (boolean),
bus_master (boolean), halted (boolean), not_ready (boolean), address_64bit
(boolean).

**3 controller_raw:** pci_command (65535), runtime_offset (u32),
doorbell_offset (u32), command (u32), status (u32), pagesize (u32), config
(u32), command_ring, dcbaa, hccparams1 (u32).

**4 events:** port_changes (u32), last_port (255), command_events (u32),
transfer_events (u32), read_errors (u32), unhandled_events (u32),
unsupported_events (u32), unmatched_events (u32), duplicate_events (u32),
port_queue_depth (u32), port_queue_peak (u32), port_queue_overflows (u32),
service_calls, service_events, sync_in_services, service_failures (u32),
processed (u32), failures (u32), root_fault (boolean).

**5 event_raw:** last_status (u32), last_control (u32),
unhandled_parameter, unhandled_status (u32), unhandled_control (u32),
last_portsc (u32), last_completion (255).

**6 protocol:** index (255), major (255), minor (255), name (u32),
first_port (255), port_count (255), slot_type (31), speed_ids (15).

**7 root_port:** index (254), port (255), speed (15), link (15), connected
(boolean), enabled (boolean), overcurrent (boolean), resetting (boolean),
powered (boolean), connect_change (boolean), enable_change (boolean),
warm_reset_change (boolean), overcurrent_change (boolean), reset_change
(boolean), link_change (boolean), config_error_change (boolean).

**8 root_port_raw:** index (254), port (255), portsc (u32).

**9 device:** index (3), incarnation, generation (u32), root_port (255),
parent_slot (255), parent_port (255), slot (255), address (127), vendor
(65535), product (65535), speed (5), state (6), attempted (boolean),
enumerated (boolean).

**10 enumeration:** index (3), incarnation, generation (u32), result (u32),
detail (u32), hub_ports (255), hub_port (255), speed (255), slot (255),
address (127), vendor (65535), product (65535), quirks (u32), config_length
(65535), stage (10), slot_attempted (boolean), slot_confirmed (boolean),
prepare_attempted (boolean), address_attempted (boolean), bulk_attempted
(boolean), ep0_failed (boolean), ep0_result (7).

**11 enumeration_midi:** index (3), incarnation, generation (u32),
configuration (255), interface (255), alternate (255), bulk_in (255),
bulk_out (255), in_cables (16), out_cables (16), in_mps (65535), out_mps
(65535), midi_found (boolean), in_found (boolean), out_found (boolean).

**12 hub_notification:** state (3), slot (255), endpoint (31), completion
(255), length (255), changes (65535), transfer_trb, notifications (u32),
ring_wraps (u32).

**13 hub_cached:** index (3), port (4), sequence, observed_us, epoch (u32),
status (65535), change (65535).

**14 history:** oldest, latest, retained (16), displaced, exhausted
(boolean), recorded (u32), consumed (u32), dropped (u32), acknowledgements
(u32), errors (u32), queued (16), last_error_port (255), failed (boolean).

**15 history_record:** sequence, observed_us, epoch (u32), port (255),
status (65535), change (65535).

**16 resources:** downstream_capacity (u32), downstream_free (u32),
downstream_owned (u32), assigned_slots (u32), pending_slots (u32),
controller_pages (u32), hub_pages (u32), downstream_pages (u32),
waiter_capacity (u32), active_waiters (u32), completed_waiters (u32),
controller_running (boolean), command_outstanding (boolean),
command_ring_failed (boolean), dispatch_failed (boolean).

**17 resource_detail:** command_waiters (u32), hub_waiters (u32),
downstream_waiters (u32), orphan_waiters (u32), waiter_high_water (u32),
command_reserve (u32), capacity_rejections (u32), duplicate_rejections
(u32), invalid_rejections (u32).

**18 transfers:** generation (u32), slot (255), active_waiters (255),
quiesced (boolean), ep0_active (boolean), ep0_failed (boolean),
ep0_submitted (boolean), ep0_complete (boolean), ep0_code (255),
ep0_uncertain (boolean), ep0_late (u32), ep0_state_valid (boolean),
ep0_state (7), out_active (boolean), out_waiter_pending (boolean),
in_started (boolean), in_pending (boolean), in_completed (boolean),
in_failed (boolean), in_code (255), endpoint_states_valid (boolean),
in_state (7), out_state (7).

**19 midi_in_transport:** generation (u32), slot (255), started (boolean),
failed (boolean), paused (boolean), queue_depth (16), queue_peak (16),
pauses (u32), ring_wraps (u32), transfers, bytes, last_completion (255),
last_arm_result (6).

**20 auto_ports:** pending (65535), next_port (4), cached_valid (boolean),
observed_us, observed_pending (65535), observed_next (4), eligible (65535),
record_ready (65535), selected (4), free_contexts (u32), waiter_headroom
(u32), resources_ready (boolean), would_admit (boolean).

**21 auto_port:** index (3), port (4), pending (boolean), epoch (u32),
cached_valid (boolean), observed_epoch (u32), observed_us, result (16),
status (65535), change (65535), generation (u32), slot (255).

**22 recovery:** generation (u32), result (12), slot (255), ep0_submitted
(boolean), ep0_complete (boolean), ep0_code (255), ep0_state_valid
(boolean), ep0_state (7), ep0_late (u32).

**23 lifecycle:** generation (u32), next (10), slot (255), waiters (255),
quiesced (boolean), disabled (boolean), cleaned (boolean), in_started
(boolean), in_pending (boolean), in_completed (boolean), executor_valid
(boolean), executor_state (3), last_action (10), steps (u32), last_result
(u32), succeeded (boolean), fault (7), executor_slot (255), command_result
(255), completion (255), observed_generation (u32).

**24 hub_topology:** root_port (255), slot (255), address (127), speed
(255), downstream_ports (255), available (boolean).

### MIDI endpoint 7

| Op | Name | Grant | Request | Reply bytes | Source kind |
|---:|---|---|---|---:|---|
| 0 | receiver | R | generation | 104 | live |
| 1 | input | R | generation | 160 | live |
| 2 | input_cable | R | cable | 80 | live |
| 3 | output | R | generation | 176 | live |
| 4 | output_losses | R | none | 88 | boot retained |

Fields in wire order; `:N` means inclusive maximum N. Unmarked fields
permit the full unsigned 64-bit range; `:u32` permits 0..2^32-1.

**0 receiver:** generation (u32), state (3), slot (255), cables (16),
transfers, events, rejected, staged (u32), queue_depth (64), queue_peak
(64), discard_unclaimed (boolean), unclaimed_dropped.

**1 input:** generation (u32), cables (16), attached (boolean), lost
(boolean), port_filtered (boolean), open_cables (65535), unclaimed_packets,
closed_events, packets, malformed, short_messages, sysex_begins,
sysex_bytes, sysex_ends, sysex_aborts, fifo_losses, queue_depth (1024),
queue_peak (1024), pending_aborts (16).

The published `port_filtered` field is true for every present input record:
input parsers accept only opened logical cables.

**2 input_cable:** generation (u32), cable (15), data_lost (boolean),
overflow_packets, dropped_packets, queue_depth (64), queue_peak (64),
pending_abort (boolean), capacity (64).

**3 output:** generation (u32), state (4), slot (255), cables (16),
accepted, confirmed, transfers, failures, full_rejections, queue_depth
(64), queue_peak (64), in_flight (16), last_error (u32), sysex_active
(boolean), sysex_cable (15), sysex_staged (3), sysex_started,
sysex_completed, sysex_payload_bytes, sysex_fragments (u32),
sysex_cancelled.

**4 output_losses:** not_submitted, submitted_unconfirmed, loss_events
(u32), invariant_violations (u32), last_valid (boolean), last_generation
(u32), last_state (4), last_error (u32), last_not_submitted (u32),
last_submitted_unconfirmed (u32).

## Identity and retained history

Managed record storage, record incarnation, device generation, connection
request epoch and xHCI slot are separate identities. The private u64
record-incarnation allocator starts at 1 before any fallible discovery or
generation assignment. Each newly admitted attempt receives a new serial.
Repeated inspection and repeated already-attempted admission retain it.
Generation assignment and the existing u32 generation-exhaustion policy are
unchanged. Safely rearmed generated records retain their previous identity
until the next attempt; safely discarded pre-generation rejected records
become absent. No unsafe record is reset to enable reuse. At UINT64_MAX
further attempt admission is rejected before old-record or hardware
mutation. Record lookup returns zero/false for unused records. The engine's
only record-creation path assigns this serial. Its generated rearm path
clears the attempt/evidence while retaining the old connection, generation
and incarnation. Its rejected-discovery rearm path clears the record only
after confirming no slot attempt, no controller ownership and an empty
acknowledged physical connection. Device-wide queries first resolve the
current nonzero generation. Slot-based transfer inspection also checks the
slot's managed generation and connection. A previous record index or slot
cannot silently identify a replacement. History retains 16 complete
sequence/timestamp/epoch/port/status/change records with one head/count.
Overwriting a retained record increments displaced. No destructive reader,
application queues or history subscriptions exist. The wire reply preserves
the original u32 compatibility counters: recorded counts notifications,
consumed is always zero, queued counts up to 16 retained notifications and
dropped counts subsequent displacements. These counters retain their
unsigned wrapping semantics, independently of full-width history identity.
History serials start at 1
and never wrap. Latest is the last allocated serial, oldest is zero when no
records are retained, retained is 0..16. A sequence above latest is FUTURE;
one no longer retained is LOST. At serial exhaustion, subsequent
notifications invalidate retained history and set exhausted. Latest remains
UINT64_MAX, retained/oldest become zero; operational lifecycle notification
and compatibility accounting continue, including queued/dropped retention
counts. This fail-closed state lasts until reboot. Per-port
cached notification copies have their own retained data; a port updated
after exhaustion has no publishable sequence. Their operational validity is
explicit and does not depend on the wrapping u32 notification counter.
EL0 changes dump captures
oldest, latest and retained once, then performs at most 16 lookups within
those fixed bounds. New events cannot extend the traversal. Displacement
stops the dump with DISPLACED/LOST; it never retries indefinitely or
reports an atomic snapshot. Observation does not consume records or prevent
another observer from traversing the same sequences.

## Sources, freshness and ownership

Controller identity/state use pcie_xhci_get_command, xhci_probe and
xhci_get_state. Protocol and root-port reads use xhci_protocol_get,
xhci_port_count and xhci_port_read. These read capability/configuration and
operational registers; they do not write PORTSC, clear status or drain an
event ring. Raw PCI/configuration, ring/DCBAA addresses and event
parameters are restricted. Public replies contain only explicitly decoded
health, capabilities and topology. Logical root ports, the internal USB 2.0
hub and managed downstream records do not identify physical socket
pairings. SuperSpeed topology is not implemented. Internal hub topology
copies usb_get_init_info and usb_hub_get_init_info from successful
initialization. Root port, USB slot/address, speed and downstream port
count are retained identity facts; available is current
usb_service_available health, not a hardware refresh or freshness claim.

Events and notification statistics copy xhci_event_get_stats,
usb_get_port_monitor_info and xhci_hub_notify_get_info. Raw last-event
words are retained evidence, initially zero; their presence is established
by the corresponding counters in events (last event: event counters;
unhandled: unhandled_events; port evidence: processed). Separate queries
can race with owner progress. No freshness guarantee is inferred from a
zero register value or counter, and no event is acknowledged by inspection.
Cached hub ports copy the existing last per-port notification status and
change words, together with capture time in timer microseconds, allocated
history sequence and the request epoch after connection-request processing.
They are ABSENT before any retained notification. They describe the read
performed by the notification owner, not a new GET_STATUS. Admission and
selection wrappers capture the results of existing owner inspections. Auto-
port replies distinguish the current pending/epoch fields from
observed_epoch/time and cached decision. A changed epoch identifies older
connection evidence; equal epochs do not promise that hardware is still
unchanged. Cached selection can outlive the decision it describes and never
reserves resources. Missing cached decisions are explicitly invalid and all
associated fields are zero. No periodic polling was added. Bare EL0 hubports and lifecycle port use
[deferred hardware requests](usb-hardware-requests.md); hubports cached
retains passive notification evidence. No firmware contains privileged
command frontends. Fixed development procedures retain their declared
synchronous setup contracts. EL0 cached views are not equivalent refreshes.
Owner-
side capture adds bounded scalar copies and timer reads only. Managed
discovery and enumeration use usb_get_device_at,
usb_managed_record_identity and usb_get_enumeration_at. Failed attempts
remain visible, including generation zero. Resource and transfer records
use xhci_resource_get_info, xhci_downstream_transfer_state and
xhci_bulk_in_stream_get_stats. Capacity/free/owned, allocated pages,
active/completed waiters and fault flags are separate fields. An owned
resource is not necessarily safe to reclaim; uncertainty, pending DMA and
quiescence remain explicit. Observation does not reclaim quarantined or
uncertain ownership. Recovery/lifecycle use
usb_enumeration_recovery_inspect_generation,
usb_lifecycle_inspect_generation and usb_lifecycle_get_run_info_generation.
These preserve the existing eligibility rules and retained executor
progress. Transfer-state inspection may invalidate/synchronize the
controller-owned output-context cache before reading endpoint state. This
bounded DMA observation is an incidental cache-maintenance effect, not
completion reconciliation, transfer reaping or permission to reuse memory.
No passive observation service calls hub status, control submission, event
dispatch, lifecycle execution or a live enumeration selection preview. MIDI uses
usb_midi_rx_get_info, midi_input_get_info, midi_output_get_info and
midi_output_loss_get_info. Device aggregate and cable-local queue counts,
overflow, dropped packets and pending terminal ABORT are separated.
Inspection neither opens a cable nor consumes a queued event or ABORT. The
full private input snapshot stays inside the trusted handler; last
event/payload, SysEx claims and native ownership tokens are never encoded.
Ordinary device-wide receiver, queue and boot-loss observations are all
restricted. Output accepted, confirmed, in-flight and not-submitted versus
submitted-unconfirmed losses remain distinct. USB confirmation does not
prove external delivery or an external organ action. Boot loss totals
remain observable after the contributing generation disappears.

## Stable scalar codes

Private enum values are translated explicitly. The lists below define the
wire numbers; omitted values are reserved. Enumeration detail, lifecycle
last_result, command_result, completion and error fields retain the
subsystem diagnostic integer evidence, interpreted with the result/stage or
last_action. They are not pointers, handles or instructions. Endpoint state
is the xHCI encoded state (0 disabled, 1 running, 2 halted, 3 stopped, 4
error, 5..7 reserved). Protocol major/minor are BCD revision bytes.
Protocol name is the xHCI four-byte name word in little-endian order. USB
status/change fields retain USB hub bit meanings; pending/eligible/ready
are port bitmasks (bit N identifies hub port N).

**usb_speed_t:** USB_SPEED_UNKNOWN=0, USB_SPEED_FULL=1, USB_SPEED_LOW=2,
USB_SPEED_HIGH=3, USB_SPEED_SUPER=4, USB_SPEED_SUPER_PLUS=5.

**usb_device_state_t:** USB_DEVICE_DETACHED=0, USB_DEVICE_DETECTED=1,
USB_DEVICE_ENUMERATING=2, USB_DEVICE_CONFIGURED=3, USB_DEVICE_ACTIVE=4,
USB_DEVICE_DISCONNECTING=5, USB_DEVICE_FAILED=6.

**usb_enum_result_t:** USB_ENUM_OK=0, USB_ENUM_NOT_READY=1,
USB_ENUM_ALREADY_ATTEMPTED=2, USB_ENUM_PORT_FAILED=6,
USB_ENUM_DEVICE_NOT_FOUND=7, USB_ENUM_UNSUPPORTED_SPEED=9,
USB_ENUM_RESET_FAILED=10, USB_ENUM_SLOT_FAILED=11,
USB_ENUM_PREPARE_FAILED=12, USB_ENUM_ADDRESS_FAILED=13,
USB_ENUM_DESCRIPTOR_FAILED=14, USB_ENUM_MPS_FAILED=15,
USB_ENUM_CONFIG_FAILED=16, USB_ENUM_PARSE_FAILED=17,
USB_ENUM_SET_CONFIG_FAILED=18, USB_ENUM_VERIFY_CONFIG_FAILED=19,
USB_ENUM_BULK_CONFIG_FAILED=20, USB_ENUM_SET_INTERFACE_FAILED=21,
USB_ENUM_MIDI_QUIRK_FAILED=22, USB_ENUM_DEBOUNCE_FAILED=23.

**usb_enum_stage_t:** USB_ENUM_STAGE_NONE=0, USB_ENUM_STAGE_DISCOVER=1,
USB_ENUM_STAGE_ENABLE_SLOT=2, USB_ENUM_STAGE_PREPARE=3,
USB_ENUM_STAGE_ADDRESS=4, USB_ENUM_STAGE_DEVICE_DESCRIPTOR=5,
USB_ENUM_STAGE_CONFIGURATION_DESCRIPTOR=6,
USB_ENUM_STAGE_SELECT_CONFIGURATION=7, USB_ENUM_STAGE_CONFIGURE_BULK=8,
USB_ENUM_STAGE_MIDI_QUIRK=9, USB_ENUM_STAGE_COMPLETE=10.

**xhci_control_result_t:** XHCI_CONTROL_OK=0, XHCI_CONTROL_NOT_READY=1,
XHCI_CONTROL_ALLOCATION_FAILED=2, XHCI_CONTROL_DMA_FAILED=3,
XHCI_CONTROL_RING_FAILED=4, XHCI_CONTROL_EVENT_FAILED=5,
XHCI_CONTROL_TIMEOUT=6, XHCI_CONTROL_TRANSFER_FAILED=7.

**xhci_hub_notify_state_t:** XHCI_HUB_NOTIFY_IDLE=0,
XHCI_HUB_NOTIFY_PENDING=1, XHCI_HUB_NOTIFY_COMPLETE=2,
XHCI_HUB_NOTIFY_FAILED=3.

**xhci_bulk_in_arm_result_t:** XHCI_BULK_IN_ARM_OK=0,
XHCI_BULK_IN_ARM_NOT_READY=1, XHCI_BULK_IN_ARM_ALREADY_STARTED=2,
XHCI_BULK_IN_ARM_ALLOCATION_FAILED=3, XHCI_BULK_IN_ARM_DMA_FAILED=4,
XHCI_BULK_IN_ARM_RING_FAILED=5, XHCI_BULK_IN_ARM_WAITER_FAILED=6.

**usb_enum_port_result_t:** USB_ENUM_PORT_ELIGIBLE=0,
USB_ENUM_PORT_SERVICE_FAILED=1, USB_ENUM_PORT_HUB_FAILED=2,
USB_ENUM_PORT_HUB_NOT_READY=3, USB_ENUM_PORT_INVALID=4,
USB_ENUM_PORT_STATUS_FAILED=5, USB_ENUM_PORT_CHANGE_PENDING=6,
USB_ENUM_PORT_DISCONNECTED=7, USB_ENUM_PORT_NOT_POWERED=8,
USB_ENUM_PORT_OVERCURRENT=9, USB_ENUM_PORT_RESETTING=10,
USB_ENUM_PORT_AMBIGUOUS=11, USB_ENUM_PORT_ALREADY_ATTEMPTED=12,
USB_ENUM_PORT_DEVICE_OWNED=13, USB_ENUM_PORT_UNSAFE_HISTORY=14,
USB_ENUM_PORT_XHCI_OWNED=15, USB_ENUM_PORT_XHCI_UNCERTAIN=16.

**usb_recovery_result_t:** USB_RECOVERY_READY=0,
USB_RECOVERY_READY_EP0_ERROR=1, USB_RECOVERY_READY_EP0_LATE_SUCCESS=2,
USB_RECOVERY_NO_FAILED_DEVICE=3, USB_RECOVERY_NO_CONFIRMED_SLOT=4,
USB_RECOVERY_ADDRESS_UNCONFIRMED=5, USB_RECOVERY_BULK_ATTEMPTED=6,
USB_RECOVERY_ALREADY_QUIESCED=7, USB_RECOVERY_EP0_ERROR_COMPLETION=8,
USB_RECOVERY_EP0_OUTCOME_UNKNOWN=9, USB_RECOVERY_EP0_FAULT=10,
USB_RECOVERY_TRANSFER_BUSY=11, USB_RECOVERY_TRANSFER_STATE_UNAVAILABLE=12.

**usb_lifecycle_action_t:** USB_LIFECYCLE_IDLE=0,
USB_LIFECYCLE_RECONCILE_IN=1, USB_LIFECYCLE_STOP_OUT=2,
USB_LIFECYCLE_STOP_IN=3, USB_LIFECYCLE_DISABLE=4,
USB_LIFECYCLE_RETIRE_IN=5, USB_LIFECYCLE_CLEANUP=6, USB_LIFECYCLE_DETACH=7,
USB_LIFECYCLE_RECYCLE=8, USB_LIFECYCLE_REARM=9, USB_LIFECYCLE_BLOCKED=10.

**usb_lifecycle_run_state_t:** USB_LIFECYCLE_RUN_DISARMED=0,
USB_LIFECYCLE_RUN_ARMED=1, USB_LIFECYCLE_RUN_COMPLETE=2,
USB_LIFECYCLE_RUN_FAILED=3.

**usb_lifecycle_fault_t:** USB_LIFECYCLE_FAULT_NONE=0,
USB_LIFECYCLE_FAULT_INSPECTION=1, USB_LIFECYCLE_FAULT_GENERATION=2,
USB_LIFECYCLE_FAULT_BLOCKED=3, USB_LIFECYCLE_FAULT_OPERATION=4,
USB_LIFECYCLE_FAULT_XHCI_SERVICE=5, USB_LIFECYCLE_FAULT_ROOT_PORT=6,
USB_LIFECYCLE_FAULT_HUB=7.

**usb_midi_rx_state_t:** USB_MIDI_RX_IDLE=0, USB_MIDI_RX_RUNNING=1,
USB_MIDI_RX_DISCONNECTED=2, USB_MIDI_RX_FAILED=3.

**midi_output_state_t:** MIDI_OUTPUT_IDLE=0, MIDI_OUTPUT_RUNNING=1,
MIDI_OUTPUT_STOPPED=2, MIDI_OUTPUT_DISCONNECTED=3, MIDI_OUTPUT_FAILED=4.

## Console and acceptance

The EL0 command inventory is usb; usb state; usb events; usb topology
[detail]; usb devices; usb enumstate record N; usb hubirq; usb hubports
cached; usb changes [status|dump]; usb resources; usb transfers G; usb
test midiin status G; usb auto [status|ports]; usb recover status G; usb
lifecycle status G; midi rx status G; midi input status G; midi output
status G; midi output losses. Existing usb auto on/off remains the original
policy client with its separate grant. Partial multi-reply output stops
explicitly on unavailable, restricted or stale information. There is no
retry of stale identities. Redundant EL1 controller/state/events/topology,
discovery/enumstate, change status/destructive dump, hubirq,
resources/transfers, recovery and lifecycle status, raw IN status and MIDI
receiver/input/output status/loss formatters are removed. Authoritative
mechanisms remain production inputs. Live hub, enumeration/recovery and
policy requests use EL0 services. Direct transport, wrap/submission/reap,
stress, DMA and synthetic fault tests use trusted development procedures;
obsolete native port setup/I/O frontends are removed. Verifier/generator
policy is [application-owned](midi-work.md), without a privileged fallback.
See the [development catalogue](development-diagnostics.md).
MIDI input selftest remains a named fixed procedure; ordinary last-event
payload presentation is retired. Run python3 -B
tools/usb_midi_observation_test.py after staging console headers. The fixed
native fixtures exercise actual history retention, counter wrap/exhaustion,
receiver FIFO/staging boundaries, callback refusal and subscriber replacement,
failed enumeration record reuse/exhaustion, real cable 15 overflow/getter
preservation, handlers, codecs, live grants and modeled hardware
observations. They are not AArch64 or physical USB acceptance. See
[testing](testing.md#automatic-console-acceptance) for
required physical execution, operational latency and regression checks.

