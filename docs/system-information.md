# System information and narrow control

Production process diagnostic observations report ordinary APPLICATION
instances as not applicable, without linking diagnostic oracle state.
Development firmware can supply retained diagnostic verdicts through the
same read-only observation contract. No observation operation executes a
diagnostic or accepts an application-selected test.

Development procedures are selected at build time; the
[fixed catalogue](development-diagnostics.md) defines their execution and
ownership contracts.

Endpoint 6 is a fixed set of named system observations and two narrow
control domains. Clients include `orgos/system.h`; commands parse and
format in EL0. It offers no arbitrary register/address access, translation,
page-table walk, caller-selected exception-frame access, test execution or
hardware administration. Memory endpoint 5 and endpoints 1 through 4 are
unchanged.

## Observation ownership and provenance

`system_information_init()` copies validated FDT metadata and PCIe DMA
properties once at boot. IPC neither reparses FDT nor queries a mailbox.
FDT interpretation passes share a bounded token reader. Successful parsing
requires one balanced root, properties before children in every node, and
`FDT_END` at the advertised structure end. Each node's cell counts describe
its children and default independently to 2/1; present counts must be single,
nonduplicated cells. Memory discovery uses one structure pass. PCIe discovery
requires exactly one matching controller and complete compatible string
lists. Failed inventory/DMA getters clear their output.
FDT addresses refer to the original firmware blob and OrgOS's relocated
copy. Offsets in public metadata are relative to that blob, not addresses.
Raw DMA cells retain firmware order, including optional SCB cells. Decoding
supports one PCI memory-space 3/2/2 tuple with nonoverflowing bus/CPU
extents; other encodings remain available as raw cells but decoded data is
unavailable. A supported decode is not proof of enforcement by OrgOS.

`pcie_dma_window_read()` reports software bookkeeping of successful inbound
programming, independently of firmware description and live raw register
readback. The existing PCIe base override, 4 GiB aperture and 3 GiB
software ceiling remain unchanged. General derivation of that ceiling from
firmware properties remains architectural debt. A configured clock/aperture
is not a measurement of physical delivery.

Cache observations use `cache_get_info()` and `mmu_get_info()`. Public data
contains line geometry, cache enablement, IDC/DIC and decoded L1
instruction policy. CTR and SCTLR raw values require low-level observation
permission. IRQ totals come from `irq.c`, UART accounting from `uart.c`,
watchdog counters from `execution_watchdog_read()`. No counter is
reconstructed from another counter or from retained evidence. Wraparound
retains each source's semantics.

IRQ records are copied through `kernel_irq_read()` under its existing IRQ
mask. Historical verification is finalized at capture; live MMU audits
remain at service admission/completion. Records distinguish delivery
source, dispatch/EOI completion, verified interrupted state and separately
authorized watchdog continuation. Compact summaries omit GPRs; authorized paged evidence
contains the original and returned raw frames. Unexpected frame corruption
still follows the existing fatal invariant path; a valid watchdog redirect
is not a corruption. The service does not consume or clear IRQ records during
observation.

Process snapshots use `el0_context_get_info()` and the
fault/timeout/diagnostic getters. Public process state includes trusted
instance identity and decoded lifetime/completion/reclamation. Termination
does not imply reclamation. Every process inspection request must name the
nonzero instance just observed; replacement returns STALE without details.
Diagnostic execution remains a distinct workload. The service cannot admit,
enter, resume, reset or replace any context. Diagnostic verdicts retain
their applicability tag.

Terminal snapshots use `terminal_get_info()` and the exact owner's context
reclamation state. Pending grant/reclaim states indicate an unfinished RX
handover; they are not successful ownership changes. Transition and UART
intentional-discard/overrun counts are distinct receive-epoch evidence. No
new epoch mechanism or hardware-empty guarantee is invented. There is no
privileged editor delimiter guard or recovery command.

Mapping geometry uses existing MMU getters, registered upper tables, linker
symbols and the immutable application descriptor. Reserved capacity,
occupied image content, rounded mapped extent and controlled-copy extent
are separate. Text has no permitted controlled-copy extent. Constants allow
reads only through occupied content, excluding page padding; writable/stack
copies cover their full regions. Stack occupied content is not tracked:
`occupied_known` is false and its occupied extent is empty. Stack guards
and gaps remain unmapped. Region queries are four fixed application
regions, not an address translation or mapping-walk facility. Only the
fixed foreground PC and stack word (SP-16) receive hardware translation
checks; their validity tags and zero-on-invalid PAs are separate. No
caller-provided address reaches AT. Current roots are idle roots during
foreground IPC; retained roots belong to their explicitly identified
evidence.

PCIe getters provide host/endpoint identity, decoded capabilities, BAR and
inbound readbacks, MSI receiver status, and GIC route state. The capability
scan is bounded by the visited-offset bitmap (at most 48 positions).
Downstream configuration reads write the existing configuration-window
selector; core-0 foreground serialization owns it, and IRQ handling never
uses that selector. This routing side effect does not alter endpoint
config, reset/reconfigure hardware, acknowledge MSI or start a transfer.
Pending register reads are the existing non-consuming safe probes; the
service never calls IRQ acknowledge/EOI or MSI quiesce. No handler performs
a deliberate hardware wait or synchronous USB transfer. Target latency
still needs checking.

USB MSI notification, mode and dispatch timing snapshots and xHCI event
latency snapshots use their existing software-owned getters. Interrupt
sequence, foreground observation, notifications and service passes remain
separate. Counts are not promises of one event per interrupt. Rearm
IMAN/ERDP and retained host-pending raw evidence require observation
permission. These narrow existing MSI observations do not expand general
USB discovery.

Each live operation is one bounded observation. Multiple replies, even for
one command, are not an atomic snapshot. A mutable counter can change
between rows; context details use expected instance identity rather than
pretending to freeze a context. Immutable boot inventories need no
generation counter.

## Disclosure and grants

Public operations reveal decoded geometry, sizes, aggregate counters,
device identity/health, terminal handover state and both contexts'
instance/execution/ reclamation state. Peer identity is observational, not
authority. Public context data excludes result registers, kernel mismatch
masks and architecture addresses. Public terminal data excludes owner
context/instance; detailed owner identity is restricted even for the
terminal-owning application.

Every raw physical/virtual address, register, BAR, root and address-bearing
execution record requires the same instance-bound observation grant used by
endpoint 5. Its trusted launch spelling remains `memory-observe`, now
covering these documented low-level observations too. No address is sent
for EL0 to hide. Denied calls publish no reply, including no partial or
redacted details.

Two independent single-owner grants use the shared instance authority
helper: `irq-control` permits IRQ arm/clear requests and their outcome
inspection; `audit-control` permits mapping-audit start/stop. Neither
implies observation, USB policy, terminal authority or the other control
domain. Terminal ownership and console image identity supply neither grant.
Trusted boot policy grants each required authority independently before
application entry. Admission requires healthy, quiescent READY/YIELDED
APPLICATION state. Every IPC checks its live instance and owned claim.
EXIT, fault, trusted cancellation, timeout and reset revoke exact-instance
grants; stale revocation cannot affect a replacement. There is no
application grant operation or privileged interactive launch command.

## IRQ request execution

IRQ_REQUEST takes ARM=1 or CLEAR=2. The entire request, reserved fields and
reply capacity are validated before queuing. One IRQ-specific pending
record contains requester context/instance, action and monotonically
increasing nonzero serial. Acceptance reports PENDING, never successful
arming. A second request while pending returns REJECTED/busy with serial
zero, leaving the original pending record intact. Serial exhaustion returns
FAILED without queueing or hardware work.

The main foreground loop calls `system_control_step()` after
lifetime/resource reconciliation and before application entry. It does
nothing during any claim or transition. It rechecks the exact grant, live
identity, original backing, idle TTBR0 and kernel regime immediately before
execution. Revoked/replaced requesters produce CANCELED; invalid idle
regime produces REJECTED. No retry or delayed surprise execution follows
either outcome. The named IRQ operation then masks IRQs inside the existing
mechanism and reports COMPLETED. There is no general queue, callback,
asynchronous IPC or scheduler.

COMPLETED ARM means existing records were cleared and one observation per
EL1h/EL0t regime was armed; it does not mean interrupt delivery occurred.
COMPLETED CLEAR means both arming flags and retained records were cleared.
A nonspurious UART 153, PCIe MSI 180 or execution-timer 30 delivery can
satisfy the corresponding armed regime, irrespective of who requested it. A
timer watchdog interrupt can record EL0 state plus its separately verified
EL1 continuation. The operation does not manufacture an interrupt or change
timer policy. Armed observations and retained records are global and
persist beyond requester death; revocation only prevents new work and
cancels unstarted work.

IRQ_REQUEST_STATUS returns the current instance's last outcome or NONE.
Another instance cannot inspect a request record; after replacement, the
new instance sees NONE when explicitly granted. No response contains a
requester address. The console reports acceptance then performs one status
query after an ordinary syscall suspension. `irq status` permits later
inspection without polling, spinning or assuming completion.

## Profiling lifetime and measurement

The MMU audit is global. START clears counters and activates; repeated
START clears again. STOP preserves counters and deactivates; repeated STOP
preserves again. Any currently granted audit controller can start/stop;
there is no persistent instrumentation owner. Termination/revocation does
not stop or reset an active audit. A future explicitly granted instance can
stop it. Public audit observations remain available after control-grant
revocation. These are the existing mechanism's semantics, not a new
instance resource.

Control reply capacity and all fields are checked before mutation. Audit
controls execute synchronously under the IPC claim through the existing
IRQ- masked mechanism. Start/stop replies are observations at that point:
transport completion and later output may add counts after START. Obtaining
observations through IPC itself contributes MMU validity-check activity.
Counter-read cost is included; root-switch audits and lock/unlock remain
excluded. Measurements include the active syscall, mapping and presentation
work; compare equivalent workloads. A malformed reply after a valid control
does not prove that it had no effect; the client reports the error and
never retries automatically.

## Wire conventions and requests

Selectors use full uint64 registers. Every reply begins with u32 result at
0 and reserved zero u32 at 4. Remaining fields are ordered u64 little-
endian slots at `8 + 8*n`; native C structs/enums/pointers are never
serialized. All replies have one exact operation-specific length, at most
256 bytes. Capacity can exceed that length. A successful transport returns
OK plus:

- AVAILABLE=0: populated operation fields.
- UNAVAILABLE=1: source unavailable, or a supported decode cannot be supplied.
- END=2: terminal index for a compact indexed inventory.
- STALE=3: expected context instance differs from the observed slot.
- ABSENT=4: no retained fault, timeout or IRQ observation exists.

Non-AVAILABLE replies contain only the result and zero data/reserved
fields. END is supported by bounded cell, IRQ-record, application-region,
process-slot and catalogue-entry inventories. STALE applies to exact
process and historical evidence bindings.
ABSENT indicates empty slot discovery or proven missing exception records.
Unsupported result combinations are malformed replies. Empty valid metadata
is not inferred from zeros.

Request classes in the inventory below are exact:

- Empty: zero bytes.
- Index: u32 index at 0, reserved zero u32 at 4 (8 bytes).
- Action: u32 action at 0, reserved zero u32 at 4 (8 bytes).
- Process: u32 slot at 0, reserved zero u32 at 4, expected nonzero u64
  instance at 8 (16 bytes). Discovery uses PROCESS_SLOT separately.

Indices: DMA cells are compact dma-ranges cells then SCB cells, with END at
combined count and EINVAL beyond it (absolute maximum 40). IRQ path 0 is
EL1h, 1 EL0t, 2 END; an unobserved path is ABSENT. Application regions are
0 text, 1 constants, 2 writable, 3 stack, 4 END. An unavailable DMA
inventory returns UNAVAILABLE for any index through absolute maximum;
greater rejects. Context IDs are exactly 0/1. Actions are exactly 1/2; high
bits are invalid.

Transport admission and controlled-copy validation are unchanged. Handler
precedence is APPLICATION claim eligibility, known full-width operation,
required grant, exact shape/reserved fields, reply capacity, argument/index
bounds, then identity/observation/control. Unknown/high-bit selectors
return ENOSYS; malformed requests/indices EINVAL; missing grant EACCES;
inadequate capacity ENOBUFS. Every error has zero reply length and leaves
reply storage unchanged. Capacity validation precedes any instrumentation
or queue mutation.

## Operation inventory

Public means eligible APPLICATION. Observe means the endpoint-5 low-level
grant; IRQ and Audit are the independent control grants. Request/reply
bytes are exact. Boot, Live, Retained and Control describe provenance, not
snapshots.

| # | Operation | Request | Reply | Grant | Source |
|---|---|---|---:|---|---|
| 0 | FDT_INFO | Empty | 72 | Public | Boot |
| 1 | FDT_ADDRESSES | Empty | 32 | Observe | Boot |
| 2 | FDT_DMA | Empty | 64 | Public | Boot |
| 3 | FDT_DMA_CELL | Index | 32 | Observe | Boot |
| 4 | FDT_DMA_DECODED | Empty | 40 | Observe | Boot |
| 5 | CACHE | Empty | 64 | Public | Live |
| 6 | CACHE_REGISTERS | Empty | 24 | Observe | Live |
| 7 | IRQ | Empty | 112 | Public | Live |
| 8 | IRQ_RECORD | Index | 248 | Observe | Retained |
| 9 | IRQ_REQUEST | Action | 40 | Irq | Control |
| 10 | IRQ_REQUEST_STATUS | Empty | 40 | Irq | Retained |
| 11 | PROCESS | Process | 192 | Public | Live |
| 12 | PROCESS_MAPPING | Process | 168 | Observe | Retained |
| 13 | PROCESS_FAULT | Process | 88 | Observe | Retained |
| 14 | PROCESS_TIMEOUT | Process | 88 | Observe | Retained |
| 15 | PROCESS_DIAGNOSTIC | Process | 88 | Observe | Retained |
| 16 | TERMINAL | Empty | 48 | Public | Live |
| 17 | TERMINAL_OWNER | Empty | 48 | Observe | Live |
| 18 | MAPPING | Empty | 104 | Public | Live |
| 19 | MAPPING_REGISTERS | Empty | 136 | Observe | Live |
| 20 | APPLICATION_LAYOUT | Empty | 192 | Public | Caller image |
| 21 | APPLICATION_REGION | Index | 152 | Observe | Caller image |
| 22 | AUDIT | Empty | 48 | Public | Live |
| 23 | AUDIT_CONTROL | Action | 48 | Audit | Control |
| 24 | PCI | Empty | 104 | Public | Live |
| 25 | PCI_REGISTERS | Empty | 48 | Observe | Live |
| 26 | PCI_DMA | Empty | 104 | Observe | Live |
| 27 | PCI_INTERRUPTS | Empty | 88 | Public | Live |
| 28 | PCI_INTERRUPT_REGISTERS | Empty | 40 | Observe | Live |
| 29 | MSI_HOST | Empty | 48 | Observe | Live |
| 30 | MSI_IRQ | Empty | 80 | Public | Live |
| 31 | MSI_IRQ_REGISTERS | Empty | 88 | Observe | Live |
| 32 | MSI_MODE | Empty | 136 | Public | Live |
| 33 | MSI_TIMING | Empty | 32 | Public | Live |
| 34 | MSI_MODE_REGISTERS | Empty | 48 | Observe | Retained |
| 35 | EVENT_DISPATCH | Empty | 64 | Public | Live |
| 36 | EVENT_LATENCY | Empty | 112 | Public | Live |
| 37 | MSI_REARM | Empty | 80 | Public | Live |
| 39 | SUPERVISOR | Empty | 208 | Public | Live/retained |
| 40 | SUPERVISOR_PREVIOUS | Instance64 | 160 | Public | Retained |
| 41 | SUPERVISOR_FAULT | Instance64 | 88 | Observe | Retained |
| 42 | SUPERVISOR_TIMEOUT | Instance64 | 96 | Observe | Retained |
| 43 | EVIDENCE | Six u64 | 256 | Observe | Retained |

## Complete reply field order

Each list below starts at offset 8 and advances 8 bytes per field. All
slots are u64; `u32` means only values 0..UINT32_MAX are canonical, and
numeric suffixes give the maximum value. Boolean fields use canonical 0/1;
IDs, paths and kinds bounded by 1 retain their numeric meaning. Unmarked
fields use the full u64 domain. These domain restrictions apply after an
AVAILABLE result. Reserved header bytes are always zero.

### FDT_INFO (0)

total_size (u32), version (u32), compatible_version (u32), structure_offset
(u32), strings_offset (u32), reservations_offset (u32), structure_size
(u32), strings_size (u32).

### FDT_ADDRESSES (1)

original_pa, copy_pa, copy_va.

### FDT_DMA (2)

child_cells (u32), parent_cells (u32), size_cells (u32), dma_count (32),
scb_count (8), decoded (1), decoded_bytes.

### FDT_DMA_CELL (3)

index (40), kind (1), value (u32).

### FDT_DMA_DECODED (4)

space_code (u32), bus_base, cpu_base, bytes.

### CACHE (5)

data_line (32768), instruction_line (32768), data_enabled (1),
instruction_enabled (1), idc (1), dic (1), l1_instruction_policy (3).

### CACHE_REGISTERS (6)

ctr, sctlr.

### IRQ (7)

handled, uart_overruns (u32), uart_discards (u32), watchdog_ready (1),
frequency, budget_ticks, arms, returns, timeouts, stale_irqs,
max_return_ticks, max_arm_ticks, max_disarm_ticks.

### IRQ_RECORD (8)

path (1), observed (1), complete (1), verified (1), source (u32),
redirected (1), entry, handler, handler_pa, handler_sp, stack_pa,
interrupted_pc, interrupted_pa, interrupted_sp, interrupted_pstate,
count_before, count_after, vbar, ttbr0, ttbr1, continuation_pc,
continuation_sp, continuation_pstate, returned_ttbr0, owner (3),
process_slot (u32), process_instance, execution_entry, sequence,
mapping_valid (mask 7: handler/stack/interrupted PA bits).

### IRQ_REQUEST (9)

outcome (5), action (2), serial, reason (3).

### IRQ_REQUEST_STATUS (10)

outcome (5), action (2), serial, reason (3).

### PROCESS (11)

id (u32), instance, state (8), workload (2), lifetime (2), reclamation (3),
termination (4), completion (2), exit_status (u32), resumptions, yields,
live_application (1), application_selector (2), association_available (1),
space_allocated (1), space_corrupt (1), space_ok (1), kernel_failures,
result, image_digest (32 raw bytes). No physical addresses are public.
Unavailable ownership encodes selector/digest zero, with an explicit false
association flag. Corrupt allocation status remains visible.

### PROCESS_MAPPING (12)

id (u32), instance, virtual_stack, physical_stack, physical_data, root,
stack_checked (1), stack_valid (1), read_pa, write_pa, space_ok (1),
entered_root, trapped_root, restored_root, kernel_failures, result,
expected_daif, switch_checked (1), space_allocated (1), space_corrupt (1).

### PROCESS_FAULT (13)

id (u32), instance, far_valid (1), pc, sp, esr, pstate, far, ec (63),
entry.

### PROCESS_TIMEOUT (14)

id (u32), instance, pc, sp, pstate, entry, started, deadline, irq_at,
continued_at.

### PROCESS_DIAGNOSTIC (15)

id (u32), instance, applicable (1), context_failures, stack_ok (1), passed
(1), fault_test (1), fault_passed (1), cross_test (1), alias_test (1).

### TERMINAL (16)

state (3), associated (1), transitions, uart_overruns (u32), uart_discards
(u32).

### TERMINAL_OWNER (17)

state (3), context_id (u32), instance, reclamation (3), transitions.

### MAPPING (18)

enabled (1), physical_bits (64), granule_4k (1), image_capacity,
image_bytes, protected_bytes, table_capacity (u32), table_count (u32),
kernel_stack_bytes, contexts (positive u32), user_window_bytes,
kernel_valid (1).

### MAPPING_REGISTERS (19)

sctlr, tcr, mair, ttbr0, ttbr1, vbar, image_base, image_end, stack_base,
stack_top, foreground_pc, foreground_sp, foreground_pc_valid (1),
foreground_pc_pa, foreground_stack_valid (1), foreground_stack_pa.

### APPLICATION_LAYOUT (20)

text_capacity, text_occupied, text_mapped, text_copy, constants_capacity,
constants_occupied, constants_mapped, constants_copy, writable_capacity,
initialized_bytes, bss_bytes, writable_mapped, writable_copy,
stack_capacity, stack_mapped, stack_copy, payload_bytes,
stack_occupied_known (1), application_selector (1..2), image_identity (32
raw bytes).

### APPLICATION_REGION (21)

index (4), capacity_start, capacity_end, occupied_start, occupied_end,
mapped_start, mapped_end, copy_start, copy_end, initialized_bytes,
bss_start, bss_end, occupied_known (1), application_selector (1..2),
image_identity (32 raw bytes).

### AUDIT (22)

active (1), calls, failures, total_us, max_us.

### AUDIT_CONTROL (23)

active (1), calls, failures, total_us, max_us.

### PCI (24)

root_complex (1), link_up (1), root_vendor (65535), root_device (65535),
secondary_bus (255), subordinate_bus (255), endpoint_present (1),
endpoint_vendor (65535), endpoint_device (65535), endpoint_class
(16777215), xhci_ready (1), usb_available (1).

### PCI_REGISTERS (25)

status (u32), revision (u32), bar0 (u32), bar1 (u32), bars_valid (1).

### PCI_DMA (26)

misc_control (u32), bar2_low (u32), bar2_high (u32), bar3_low (u32),
endian_control (u32), bar1_low (u32), bar1_high (u32), configured (1),
bus_base, cpu_base, aperture_bytes, software_limit_bytes.

### PCI_INTERRUPTS (27)

interrupt_line (255), interrupt_pin (255), capabilities (1), msi_present
(1), msi_enabled (1), msi_64bit (1), msix_present (1), msix_enabled (1),
msix_masked (1), capabilities_scanned (48).

### PCI_INTERRUPT_REGISTERS (28)

msi_offset (255), msix_offset (255), msi_control (65535), msix_control
(65535).

### MSI_HOST (29)

revision (u32), target_low (u32), target_high (u32), data_config (u32),
pending (u32).

### MSI_IRQ (30)

total (u32), hardware (u32), last_time_us, notification_valid (1),
irq_sequence (u32), last_observed (u32), notifications (u32),
service_passes (u32), last_time_valid (1).

### MSI_IRQ_REGISTERS (31)

last_status (u32), gic_valid (1), enabled (1), pending (1), edge_triggered
(1), priority (255), targets (255), host_valid (1), host_pending (u32),
last_status_valid (1).

### MSI_MODE (32)

enabled (1), faulted (1), disarm_failed (1), usb_available (1),
last_rearmed (u32), rearms (u32), failures (u32), fault_stage (u32),
pending_deferrals (u32), unexpected_pending (u32), irq_dispatches (u32),
catchup_dispatches (u32), fallback_dispatches (u32), skipped_dispatches
(u32), fallback_progress (u32), fallback_idle (u32).

### MSI_TIMING (33)

samples (u32), total_us, max_us.

### MSI_MODE_REGISTERS (34)

fault_pending (u32), last_rearm_iman (u32), last_rearm_erdp,
fault_pending_valid (1), rearm_valid (1).

### EVENT_DISPATCH (35)

calls (u32), idle (u32), progress (u32), errors (u32), zero_us (u32),
total_us, max_us.

### EVENT_LATENCY (36)

foreground_events (u32), synchronous_events (u32), port_wait_events (u32),
correlated_events (u32), uncorrelated_events (u32), foreground_samples
(u32), synchronous_samples (u32), port_wait_samples (u32),
latency_total_us, latency_max_us, foreground_latency_us,
synchronous_latency_us, port_wait_latency_us.

### MSI_REARM (37)

iman_pending (u32), ehb_busy (u32), both_clear (u32), state_failures (u32),
post_checks (u32), post_idle (u32), post_progress (u32), post_failures
(u32), post_irq_changes (u32).

## Semantic field rules

Context state codes are EMPTY/READY/RUNNING/YIELDED/EXITED/FAULTED/SYSCALL/
INTERRUPTED = 0..7. Workload NONE/DIAGNOSTIC/APPLICATION = 0..2; lifetime
NONE/LIVE/TERMINATED = 0..2. Reclamation NONE/PENDING/BLOCKED/COMPLETE =
0..3 is an explicit translation, not the kernel's native enum layout.
Termination NONE/EXIT/FAULT/TRUSTED/WATCHDOG = 0..4; completion
NONE/DIAGNOSTIC/ APPLICATION_EXIT = 0..2. `exit_status` holds canonical
uint32 two's-complement signed-int32 bits only with APPLICATION_EXIT,
otherwise zero. `live_application` means trusted live APPLICATION identity,
not a grant or admission guarantee.

Terminal KERNEL/GRANT_PENDING/APPLICATION/RECLAIM_PENDING = 0..3. Owner
data is UNAVAILABLE when no exact association exists. Its reclamation code
belongs to the exact owner, independently of handover state. Public
terminal state contains no owner identity. All public peer context
identities remain public regardless of whether restricted details are
available.

DMA cell `kind` is 0 dma-ranges, 1 SCB; index is the combined requested
index. A successful supported FDT decode has nonzero bytes; otherwise the
public `decoded` flag and `decoded_bytes` are zero. The decoded addresses
operation returns UNAVAILABLE for unsupported shape/extent. Programmed DMA
fields after `configured` are zero unless successful programming was
recorded. Raw live register readback remains distinct from that software
record.

IRQ record `path` echoes 0/1. Complete/verified/redirected are separate
flags; count_before/after are retained dispatch totals. The interrupted
fields always refer to entry, continuation fields to the selected return,
and returned_ttbr0 to return regime. Mapping validity bits distinguish
unavailable PAs from numeric zero. Raw ESR/FAR and GPRs are available only
in the authorized paged record; IRQ ESR/FAR are not fault syndromes. Context mapping switch_checked distinguishes actual
entry/root evidence from an unentered context; stack_checked distinguishes
translation evidence from an unprobed stack. Raw BAR values are unavailable
without bars_valid. Context fault FAR is zero when far_valid is false.
Context timeout includes interrupted execution, entry token, raw counter
ticks and trusted return time; it is not a synchronous fault syndrome.

Control outcome NONE/PENDING/COMPLETED/REJECTED/FAILED/CANCELED = 0..5.
Reason 0 means none, 1 invalid idle regime, 2 revoked identity/authority or
serial exhaustion, 3 busy. NONE has zero action/serial/reason. PENDING has
nonzero serial/action and zero reason. A busy rejection or failed admission
has serial zero and does not replace a retained pending/completed request.

Mapping image_bytes is linked physical span, not file length. Protected
bytes cover rounded protection blocks from physical zero and can exceed
that span. Image_capacity is the existing 16 MiB physical-end limit. Table
capacity/count are reserved/registered upper tables. Fixed
kernel/application layout bounds are observed; no arbitrary address
argument is accepted.

Application region extents are half-open. Immutable occupied and mapped
ends can differ; permitted constant reads exclude that padding. Text
copy_start/end are both zero because controlled copying of text is denied.
Writable occupied extent ends at BSS end and can include alignment gaps;
initialized_bytes and BSS bounds remain separate. Its mapped/copy extent
covers reserved writable capacity. Stack occupied_known is false, not a
claim that the stack is unused. Guards/gaps are outside every region and
stay unmapped. Permissions, W^X and alias denial are unchanged and no
observation grants address access.

`last_time_valid` and `last_status_valid` use a sticky IRQ-owned
observation flag set only on a real nonzero hardware MSI pending status.
They are not inferred from wrapping counts or a plausible timestamp.
Invalid associated timestamp/status values are zero. This does not change
dispatch/EOI policy.

`fault_pending_valid` and `rearm_valid` independently tag retained MSI-mode
raw observations. Invalid associated raw values are zero.

`notification_valid`, `gic_valid` and `host_valid` independently tag their
subsequent observation groups: associated values are zero when invalid.
`irq_sequence`, `last_observed`, `notifications` and `service_passes`
distinguish hardware delivery and foreground consumption. Event latency
values are in microseconds, watchdog timing values in raw counter ticks,
audit timing in microseconds. Means can be derived only when the associated
sample count is nonzero. L1 instruction policy retains decoded CTR field
0..3; line sizes are positive powers of two of at least four bytes.

## Public client and frontend boundary

Each named getter in `orgos/system.h` returns a typed info struct plus
`call.status`, `call.bad_reply` and result. Request helpers are
`orgos_system_request_irq(action)` and
`orgos_system_set_audit_control(action)`. They make one call, validate
exact length/status/result, reserved bytes, canonical scalar domains,
identity echoes and relevant extent/validity rules. Malformed responses
return EINVAL with bad_reply true and zero data. Normal service/transport
errors retain their status with bad_reply false. A valid
UNAVAILABLE/END/STALE/ABSENT remains successful transport, with zero data.
Check call status and result before using info. No helper prints,
traverses, allocates, retries or depends on console/private kernel headers.

The EL0 command family is `fdt [memory|dma]`, `cache`, `irq
[arm|clear|status]`, `process status <slot>`, `terminal [status]`, `kmap
[audit [status|start|stop]]`, and `pci [dma|interrupts|msi [irq|mode]]`.
Counts and fixed capacities bound traversals; terminal indexed requests
confirm END. All formatting uses the checked shared formatter and normal
syscall output suspensions. Output failure stops further queries; errors
and restrictions are labeled without printing unverified values. No command
forwards privileged text or invokes a test.

Redundant EL1 FDT/cache/IRQ observations and IRQ arming, context status,
terminal ownership status, mapping observations/audit controls and PCIe/MSI
observations are removed. Named fixed development procedures retain
SVC/exception, context lifecycle, mapping, allocator/protection/backing,
DMA and MSI tests with their existing typed execution/cleanup contracts.
MSI mode on/off uses the independent [policy contract](subsystem-policy.md).
No privileged editor, manual launch command or command dispatcher remains.
See [testing](testing.md) for physical acceptance.

The independent MSI service control is operation 38, specified in
[subsystem policy](subsystem-policy.md). Its synchronous bounded owner
transition is separate from the existing IRQ test request/deferred control
contract and preserves the mode observation operations above.


## Retained console supervisor observations

The existing endpoint 6 also implements four read-only operations. All
use the existing eight-byte result header, followed by little-endian
64-bit slots. Completion status is canonical sign-extended signed 32-bit.
No request supplies authority, mutates policy or initiates recovery.

| Operation | Request | Exact reply | Authority |
| --- | --- | --- | --- |
| SUPERVISOR (39) | Empty | 208 bytes | Eligible APPLICATION |
| SUPERVISOR_PREVIOUS (40) | Expected full-width instance, 8 bytes | 160 bytes | Eligible APPLICATION |
| SUPERVISOR_FAULT (41) | Expected nonzero instance, 8 bytes | 80 bytes | Memory observation |
| SUPERVISOR_TIMEOUT (42) | Expected nonzero instance, 8 bytes | 96 bytes | Memory observation |

SUPERVISOR fields: `automatic, phase, degraded, context,
instance,
required_grants, assigned_grants, attempts, replacements, terminations,
unexpected_total, unexpected_window, short_chain, previous_instance,
previous_outcome, previous_exit_valid, previous_exit_status, last_launch,
stage_since, admitted_at, running_at, next_start, now, reclamation,
terminal`.

SUPERVISOR_PREVIOUS fields: `context, instance, outcome, termination,
completion, exit_valid, exit_status, admitted_at, running_at, ended_at,
reclamation, terminal, launch_result, required_grants, assigned_grants,
fault_valid, timeout_valid, context_state, kernel_failures`.

SUPERVISOR_FAULT fields: `context, instance, vector, pc, sp_el0, esr,
spsr, far_valid, far, entry`. Invalid FAR is zero. SUPERVISOR_TIMEOUT fields:
`context, instance, vector, pc, sp_el0, spsr, entry, started, deadline,
irq_at, continued_at`. Watchdog IRQ observations do not fabricate ESR/FAR.

Absent or stale evidence returns the corresponding result with a zero body.
An expected identity mismatch never substitutes a new record. Zero identity
is valid only when asking for bootstrap metadata with no admitted instance;
it is invalid for architectural details. Application clients validate exact
reply sizes, enum/boolean/mask bounds and signed encoding.
`orgos_system_get_supervisor*` provides typed observations; the local
`supervisor` command owns formatting. The [supervisor
contract](console-supervisor.md) defines phase/outcome encodings,
independent grants, retained-record limits and recovery policy. Public
metadata contains no architectural addresses.

## Paged execution evidence (43)

The [execution evidence contract](execution-evidence.md) specifies capture,
retention and the six-page interface. `evidence_abi.h` defines field offsets
and availability/validation flags. All pages require Observe permission.
They bind kind/index/exact instance/execution entry/IRQ capture token/page;
a stale binding returns STALE without details. Page zero discovers entry
and token, later pages must retain them. Each reply fits the unchanged
256-byte copied transport. No request supplies a VA to inspect. Historical
reads do not walk original user mappings or consult original metadata.

Current process mapping observations distinguish allocated backing and
quarantined ownership. EMPTY process slots have no allocator space; a
zero-instance process or mapping query is rejected; slot discovery reports
EMPTY separately. A retained terminated process keeps its backing until
successful exact destruction.


## Application image observations

Application layout and region replies describe the calling process's
canonical image. They include its catalogue selector and 32-byte build
digest by value; the console labels them as the calling process image.
Layout replies are 192 bytes and region replies 152 bytes. Boot memory
reporting enumerates selected images and separately reports aggregate
storage and inter-image padding. These observations do not select images,
grant authority or expose general process management. Historical exception
and supervisor evidence retains its captured image digest after reuse.

Process selectors are unsigned 32-bit values. The kernel checks requests
against configured capacity; codecs check returned selector/instance
associations against their request. `kmap` reports configured capacity and
`process list` enumerates that count. `process status SLOT` inspects any
valid slot. IRQ record indices remain the two architectural EL1/EL0 paths;
an IRQ record's captured process selector has the independent process
selector contract. IRQ evidence rejects indices outside those two paths
before accessing its fixed record array.

## Catalogue and process discovery

The [structured observation contract](process-observation.md) specifies
PROCESS_TABLE (44), PROCESS_SLOT (45), CATALOGUE (46) and APPLICATION (47),
including bounded enumeration, unpublished quarantine and exact-instance
inspection. These reuse the existing system endpoint and copied transport.
Catalogue-wide logical metadata is independent of calling-process layout
and region observations. No new address-translation or control API exists.
