# Complete console migration plan

## Destination and package boundaries

H2.10 completes ordinary console migration to EL0 and removes the ordinary
EL1 interpreter and interactive editor from the production kernel. Essential
trusted bootstrap, exception, fault, invariant and panic output remains.
Drivers and service implementations may continue executing at EL1.

Each package ends with build inspection, proportionate verification and
developer acceptance before the next implementation package begins. Build
success is distinct from on-device operation and physical MIDI delivery.
The accepted H2.10.1 audit supplies the command/subcommand inventory and
individual diagnostic dispositions. This plan orders their implementation.

This primarily serves Horizon II. Public MIDI clients also serve Horizon I;
graphics, touchscreen and configuration work need not await generalized
processes, scheduling or protected service processes.

## Architectural decisions

- Preserve endpoint 0 as reserved, 1 as echo, 2 as raw console, 3 as time
  and 4 as USB, including existing operation identifiers and wire formats.
  Add memory information at 5, system information/control at 6 and MIDI at
  7. Domains serve applications through structured binary operations and
  public clients. No raw command forwarding or privileged execution service.
- Enlarge static application capacities to 128 KiB text, 32 KiB constants,
  16 KiB private writable storage and 4 KiB stack in H2.10.3. Capacity,
  logical content and rounded mapped extent remain distinct. Preserve
  constant-padding copy restrictions, unmapped guards, immutable mappings,
  peer isolation and independently compiled images. No enlargement belongs
  to H2.10.2.
- Application lifetime and reclamation are application-independent
  mechanisms. Console supervision consumes their results and requests
  replacement; it does not own cleanup, instance identity or resource reuse.
  Gate reset and admission from EXITED as well as explicit replacement.
- Separate involuntary execution interruption from the policy decision to
  terminate an application that exceeded its budget. Preserve the saved
  application frame and trusted continuation. The first consumer may choose
  termination, but the interruption mechanism must not unnecessarily
  prevent future resumable preemption. No scheduler is introduced here.
- Bind MIDI resource IDs to trusted context/instance associations. Keep
  native handles and SysEx claims in trusted bounded tables. Peer copies,
  guesses, stale definitions and replacement generations grant no access.
  Public binding observations do not consume shared history; destructive
  history access is a separately restricted operation.
- Give administrative operations independent live instance-bound grants.
  Application image identity and terminal ownership confer no service
  administration authority. Trusted boot policy chooses grants explicitly;
  a replacement receives newly evaluated grants for its fresh instance.
  Revocation does not roll back persistent subsystem policy.
- Submit bounded USB-specific requests for later foreground work. Do not
  perform enumeration, recovery or live hub control queries under an IPC
  claim. Remaining synchronous hardware execution outside IPC remains
  architectural debt; acceptance must measure its operational latency.
- Preserve useful named, fixed diagnostic procedures with explicit slot,
  mapping, claim, terminal and hardware preconditions. Share development
  firmware where execution contracts permit, selecting fixed procedures
  through trusted build/boot policy. Separate images are justified only by
  incompatible execution environments. Isolate mechanisms progressively
  as their EL1 frontends retire. No general-purpose privileged interpreter
  or generic execute-test IPC operation is allowed.
- Automatically start the console and replace it with a fresh instance
  after the applicable lifetime decision. Retain termination evidence before
  reset. Distinguish intentional completion, unexpected termination,
  deterministic admission failure, and temporarily blocked cleanup or
  terminal handover. Choose restart/backoff limits in H2.10.15; the earlier
  three-failures/ten-seconds suggestion is not an adopted policy.
- Prove interpreter/editor removal through source and final-image
  inspection. A renamed or hidden ordinary command table in the normal
  production image does not satisfy removal.

## Ordered work packages

Each stopping point below requires developer acceptance. Later packages
describe planned behavior, not implemented interfaces.

### H2.10.2 — Shared presentation and application parsing

Objective: independently compile the OrgOS formatter for kernel and
userspace, preserve its trusted callback API and add immediate propagation
of output failure. Adapt EL0 commands to local presentation staging. Supply
owned freestanding stdarg and reusable application-private token/numeric
helpers. Separate trusted output from EL1 editing and dispatch.

Modules: common formatter/header, userspace public format/stdarg headers,
console application argument helpers and commands, trusted console output,
Makefile and exact image dependency allowlists. Depends on the accepted
audit; IPC, authority and layout contracts remain unchanged.

Verification: build/check both application selections; focused formatting,
full-width/overflow parsing and failure-stop checks; actual EL0 help,
context, uptime, USB status and malformed-subcommand operation on hardware.
Preserve literal echo and reject complete malformed arguments before calls.

Retirement: isolate trusted output now. Retain EL1 help and uptime while
the diagnostic image/recovery path needs them; delete duplicated operational
frontends after their replacement is usable in the relevant image.
Stop with reusable foundations and the existing operational console.

### H2.10.3 — Static application capacity

Objective: implement the approved capacities as one coordinated layout
transition. Modules: el0_layout, both linkers, image packaging/descriptor,
MMU construction/exact validation, backing/admission, copies, mapping
diagnostics and memory reporting. Depends on .2.

Contract: capacities do not map unused text/constants or authorize padding
copies. Preserve guards, RX/R/RW-XN permissions and private backing.
Verification: both image selections; first/last/cross-page copies, padding
rejection, peer isolation, scrub/reuse and actual mapping observations.
Retire no command. Stop at a validated enlarged static layout.

### H2.10.4 — Application lifetime and authority mechanisms

Objective: add application-independent resource revocation, bounded cleanup
progress and cleanup-gated reuse. Modules: context/admission, syscall
completion, resource lifecycle and narrow grant association helpers;
console session becomes a consumer. Depends on .3.

Contract: trusted instance identity, retained evidence and resource
tombstones survive as needed across EXIT, fault, reset and replacement.
Authorization checks live grants, never image identity or terminal state.
Preserve existing USB grant semantics. Verification: stale/peer authority,
all reuse paths and blocked cleanup. Retire no command. Stop with lifecycle
mechanisms usable independently of a console and before MIDI exposure.

### H2.10.5 — Application execution interruption and watchdog policy

Objective: timer-driven interruption of a nontrapping application, with a
separate budget-violation termination policy. Modules: timer/GIC/IRQ,
exception/context transition, IRQ evidence and lifetime completion.
Depends on .4.

Contract: save the interrupted frame and restore the trusted continuation
only for the exact active application instance. Keep policy classification
separate from register/mapping mechanics; retain a route to later resumable
preemption without implementing scheduling. No cleanup in the IRQ.
Verification: nontrapping application, normal traps/IRQs, retained evidence,
idle restoration and unaffected fatal invariants. Retire no recovery path.
Stop at accepted interruption and the initial watchdog consumer.

### H2.10.6 — Memory information vertical slice

Objective: cached startup firmware observations plus live allocator/mapping
information and indexed firmware/processed inventories. Modules: startup,
FDT/physmem/page/MMU getters, endpoint 5, public client and EL0 handlers.
Depends on .2 through .4.

Contract: distinguish installed estimate, firmware ARM low allocation, FDT
banks, processed reservations, mapped RAM and allocator accounting. Label
cached observations and validity; no live mailbox waiting under IPC.
Verification: actual EL0 observations, absent/invalid indices and reply
capacity/authorization. Retire replaced EL1 memory, FDT memory, physmem,
page observations and uptime when operational/recovery dependencies permit.
Stop at useful structured memory information.

### H2.10.7 — System and hardware information

Objective: bounded board/cache/PCI/IRQ/image/context/terminal observations
and narrow profiling/IRQ-observation controls. Modules: authoritative
getters, endpoint 6, public client and application handlers. Depends on
.4 and .6.

Contract: ordinary decoded summaries versus authorized raw addresses and
configuration; preserve provenance. Execute observation arming after claim
release where required. Verification: actual observations, denied controls,
unchanged configuration and retained IRQ evidence. Retire matching EL1
observations/profiling frontends. Stop with explicit system contracts.

### H2.10.8 — USB and lower MIDI observations

Objective: managed device/topology/enumeration/resource/lifecycle discovery
and layered MIDI receive/output/loss status. Modules: USB/xHCI/MIDI getters,
endpoint 4 extensions, public clients and EL0 presentation. Depends on
.4 and .7.

Contract: bounded record iteration, explicit absence/end/staleness and record
incarnations before device generation assignment. No coherent multi-call
snapshot promise. Replace destructive USB change dump with non-consuming
sequence inspection. No live hub transfer in status handlers.
Verification: disconnect/reuse traversal, loss and resource observations,
malformed queries and sensitive-field access. Retire passive EL1 frontends
and isolate their diagnostic companions progressively. Stop at usable USB
discovery/status. The [observation contracts](usb-midi-observations.md)
define the operation inventory, cached/live boundary and retained EL1
exceptions.

### H2.10.9 — Authorized subsystem policy

Objective: USB enumeration policy, MIDI automatic attachment and MSI service
mode controls. Modules: resource-specific grants, USB/MIDI owners, clients
and application handlers. Depends on .4, .7 and .8.

Contract: keep USB endpoint 4 operation 1 unchanged. New policies require
their own live grants; disabling attachment does not release existing
owners. Verification: granted/denied calls, revocation/replacement,
persistent policy and safe MSI disarm/polling. Retire corresponding EL1
controls after acceptance. Diagnostic firmware retains controls needed
to establish exclusive-test preconditions until diagnostic isolation.
The [policy contracts](subsystem-policy.md) define the independent grants,
wire results, transition evidence and execution boundary. Stop with useful
authorized policy operations.

### H2.10.10 — Deferred USB hardware operations

Objective: bounded requests/completion records for manual enumeration,
recovery and live hub status refresh. Modules: USB request records and
foreground owner execution. Depends on .4, .8 and .9.

Contract: recheck connection epoch/generation and resource ownership before
execution; no unbounded queue, nested service loop or asynchronous IPC.
Cancel unstarted requests on requester death; retain responsibility for
started work and uncertain ownership. Report partial recovery explicitly.
Verification: denied, duplicate/stale requests, retained attempts and safe
cleanup. Measure command response, foreground service gaps and MIDI impact
of remaining synchronous hardware execution; document limits as debt.
Retire live-query/manual recovery frontends and isolate transport tests.
The [USB request contract](usb-hardware-requests.md) specifies selectors
25..33, four retained records, exact target identities, independent hardware
authority, owner/admin disclosure, acknowledgement and displacement.
Console firmware excludes duplicate hardware frontends; diagnostic firmware
retains setup paths until diagnostic isolation (.14) and final removal
(.16). Native execution/lifetime fixtures verify boundary cases; actual EL0
hardware execution and latency remain explicit developer acceptance checks.
Stop with bounded request admission and observable execution outcomes.

### H2.10.11 — Public MIDI discovery and resource ownership

Objective: endpoint 7 discovery/provisioning, open/inspect/close and trusted
instance-owned resource tables. Modules: registry/logical I/O, public
client, endpoint and resource lifecycle hooks. Depends on .3, .4, .8, .9.

Contract: expected definition serial/generation, unique public resource
IDs, restricted provisioning and destructive shared history, non-consuming
public binding observations. Preserve one current logical open; retired
handles cannot acquire replacement authority. Verification: peer/guessed/
copied/stale handles, BUSY opens, ambiguity and cleanup-gated reuse.
Retire corresponding EL1 port frontends and isolate useful diagnostics.
The [MIDI resource contract](midi-resources.md) defines selectors 8..17,
64 global/32 per-instance records, compare-with-absence provisioning,
original-handle retirement, non-consuming binding observations, restricted
shared dequeue and cleanup-gated reuse. Native open/close/session arrays
remain until their I/O and operational-policy consumers migrate or are
isolated. Public event and SysEx operations extend this boundary in the I/O layer.
Stop at safe reusable discovery/handle lifecycle.

### H2.10.12 — Public MIDI input, output and SysEx

Objective: event reads, short writes, SysEx sessions and claim cleanup.
Modules: endpoint/client, logical MIDI I/O and lifetime cleanup. Depends
on .11. Use stable explicit service results separate from IPC status.

Contract: validate complete payloads, return exact accepted prefixes,
preserve terminal ABORT/loss ordering, retained original-generation input
and device-wide SysEx exclusion. Never reclaim DMA on application death.
Verification: physical bidirectional MIDI, queue full/empty, loss,
disconnect/reconnect, cancellation during termination and uncertain work.
Retire EL1 read/write/SysEx frontends after replacement; retain direct
transport coverage in isolated procedures. Stop with reusable public I/O.
The [I/O contract](midi-io.md) defines selectors 18..27, fixed 64/32 session
records, explicit history release, exact-prefix submission and native
claim cancellation before permission close. Independent reclamation uses
one session and one resource attempt per pass. Blocked reasons remain
observable; reset and replacement remain gated. Console firmware excludes
ordinary native I/O/SysEx frontends; diagnostic firmware retains development
setup pending isolation. Native handles/open/close remain for .13 consumers.
Physical acceptance includes external MIDI capture and latency observations.

### H2.10.13 — Application-owned MIDI operational policy

Objective: move receive verification and paced generation to EL0 using
public time/MIDI clients. Modules: application background steps, bounded
observations and removal of console-native handle/session policy storage.
Depends on .12.

Contract: bounded receive/output work, pinned identities, no catch-up
bursts or speculative retransmission; preserve manual/automatic verifier
semantics. Verification: existing patterns, stop/reset, output pressure,
stale handles and physical external capture. Retire privileged verifier/
generator frontends and policy calls, preserving subsystem servicing.
Stop with ordinary application activities replacing console-owned policy.
The [application work contract](midi-work.md) defines editor/presentation
checkpoints, exact resource pins, non-consuming restricted readiness and
unchanged start preconditions. Native policy and foreground calls are
removed; console production inputs exclude native port setup/formatting.
Native setup frontends are retired by the diagnostic isolation below.

### H2.10.14 — Complete diagnostic isolation

Objective: finish the progressive isolation begun with each retired
frontend. Modules: named fixed procedures and explicit production versus
development source selection. Depends on relevant migrated mechanisms.

Contract: each procedure declares EMPTY-slot, idle-root, no-claim,
terminal and exclusive hardware requirements. Reuse one development image
for compatible procedures; introduce a distinct image only where required
by its execution environment. No general privileged command parser or
generic execute-test IPC. Preserve underlying ownership/protection tests.
Implementation: [fixed procedure catalogue](development-diagnostics.md)
with trusted build selection, a separate development source directory and
compile-time fixture gates in shared drivers. Both existing application
selections remain usable in production and development environments. No
runtime diagnostic command parser or generic diagnostic IPC operation
remains. Former temporary recovery editing and manual admission/stepping
frontends are now removed from both firmware selections.

Verification: named procedure contracts, malformed build selection,
modeled refusal/progress/uncertain retirement, existing host mechanisms and
final source/object/ELF isolation. Physical execution and accepted MIDI
performance require target acceptance. Stop before automatic supervision.

### H2.10.15 — Trusted startup and console supervision

Objective: default console image/automatic launch, explicit boot grants,
fresh-instance replacement and recovery policy. Modules: startup/session
supervisor consuming application lifetime/interruption/resource mechanisms.
Depends on .4, .5 and .10 through .14.

Contract: retain termination evidence before reset. Distinguish intentional
completion/restart, unexpected fault or watchdog termination, deterministic
admission failure, temporarily blocked cleanup, and pending terminal
handover. The [supervisor contract](console-supervisor.md) selects a third
unexpected termination cutoff within ten seconds, a separate third short
run cutoff, 250 ms restart pacing and five-second blocked-stage deadlines.
Replacement re-evaluates all eight independent grants and preserves input
epochs. No fallback opens an EL1 editor.
Verification: cold boot and each outcome, continuous input, failed grants,
blocked cleanup and repeated failure. Ordinary launch/stepping is absent
from production operation. Host actual-path failure fixtures and final
image isolation supplement physical startup, MIDI and profile acceptance.
Stop with usable automatic lifecycle before interpreter source removal.

### H2.10.16 — Remove the ordinary EL1 interpreter and editor

Objective: delete ordinary privileged registration, dispatch, parsing,
interactive editing and their normal-loop dependencies. Modules: console
frontend files/headers, main/session and explicit build source selection.
Depends on .15 and an accepted disposition for every audited operation.

Contract: essential privileged output and useful development mechanisms
survive independently. Verification: source review and final ELF/object/
string inspection establish absence of ordinary tables/editor state and
callers; test actual startup/recovery. No hidden/renamed production parser.
Stop with actual interpreter/editor retirement.

### H2.10.17 — Integrated acceptance and closure

Objective: establish the complete destination and current-system
documentation. Depends on .16. Require ordinary boot into EL0, useful
system/USB observations, authorized administration, physical bidirectional
MIDI, ownership/cleanup, completion/fault/interruption recovery, retained
evidence and useful development diagnostics. Inspect both source and final
image for interpreter/editor removal. Preserve separate local acceptance,
USB confirmation and external delivery evidence. Stop at H2.10 closure.

## Verification restraint

Prefer actual EL0 commands and existing hardware operation. Add only
focused cases for malformed protocol, output failure, peer/stale authority
and fault/interruption conditions that ordinary operation cannot express.
Reuse useful existing diagnostics without repeating every historical
acceptance procedure. No acceptance applications, private test protocols,
generated acceptance metadata or general native testing framework.

Record limitations rather than inferring hardware acceptance from builds,
host checks or synthetic state. Preserve MIT licensing and existing
subsystem ownership throughout. Generalized application/process management,
scheduling and protected service processes remain subsequent work.

## Privileged frontend dispositions

| Former privileged frontend | Authoritative replacement or retirement |
| --- | --- |
| Command table, help generation, editor, line buffer and argument parser | Deleted; application-local EL0 command/editor modules |
| help, uptime and ordinary presentation | EL0 help and time client |
| Manual console launch and grant options | Automatic context-0 admission and explicit independent boot grants |
| Application admission/resume/reset commands | Automatic supervisor policy; native APIs retained for fixed procedures |
| Terminal ownership/status | Existing terminal mechanism and EL0 structured observations |
| Editor recovery guard and recovery command | Deleted; kernel receive-epoch isolation retained |
| FDT, memory, allocator, mapping and context observations | Public endpoint-5/6 clients with existing restricted details |
| IRQ/audit/MSI controls and evidence | Independent live grants and structured endpoint-6 requests |
| USB/MIDI observations and subsystem policy | Endpoint-4/7 public clients and independent authority |
| USB enumeration/recovery/live queries | USB deferred foreground owner and retained request observations |
| MIDI provisioning, opens, events, output and SysEx | Endpoint-7 resources/sessions and native reclamation |
| Native verifier, paced generator and console handle/session arrays | EL0 bounded work policy; trusted resource/session tables remain native owners |
| Protection, syscall, IPC, watchdog, DMA/USB and transport tests | Named fixed development procedures; see catalogue |
| Trusted boot, exception, fatal, subsystem and diagnostic output | console_output, shared formatter and UART; no input interpretation |

Source deletion and source/link/ELF/section/disassembly inspection establish
interpreter absence in production and development, separately accounting
for embedded EL0 code and constants. Integrated physical acceptance and
H2.10 closure remain the subsequent package's responsibility.
