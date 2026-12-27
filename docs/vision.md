# OrgOS — Project Vision and Development Roadmap

## 1. What OrgOS is

OrgOS is an independently developed, bare-metal operating system for the
Raspberry Pi 4B, written primarily in GNU17 C.

Its first application is a configurable touchscreen MIDI controller for a
custom-built organ console using Hauptwerk.

However, OrgOS is intended to become a genuine, more general-purpose operating
system, with a **microkernel architecture as its long-term design objective**.

The organ controller supplies the initial practical requirements. It does not
define the permanent limits of the operating system.

Writing the operating system is itself an important objective of the project.
Much of the implementation is therefore deliberately developed from first
principles, while retaining the freedom to use established standards, sound
algorithms and appropriately licensed third-party code.

**Guiding principle:** Build a useful application while allowing the operating
system to develop independently, through small, complete and architecturally
coherent increments.

## 2. Development model: three independent horizons

Development is organized into three horizons:

- **Horizon I — Application:** Deliver the configuration-driven touchscreen
MIDI controller.
- **Horizon II — Architecture:** Evolve the existing implementation towards a
maintainable, microkernel-based operating system.
- **Horizon III — Expansion:** Explore wider operating-system capabilities
beyond those immediately required by the organ controller.

These horizons are **distinct but not sequential**.

Work may proceed on any horizon at any time, according to available hardware,
developer interest, technical opportunities and immediate requirements.

For example, while awaiting touchscreen hardware, development may concentrate
on an isolated kernel mechanism or a general operating-system facility.

### Bounded work units

Every excursion into any development horizon must:

1. Have a clearly defined objective.
2. Have an explicitly limited scope.
3. Establish testable acceptance criteria.
4. Be independently reviewable.
5. Leave OrgOS buildable and operational.
6. Preserve established interfaces unless a complete, validated transition is
part of the work.
7. Reach a definite stopping point before another substantial undertaking
begins.

A completed, bounded work unit on one horizon must never prevent continued
progress on either of the others.

Where an architectural change would require coordinated modifications across
several subsystems, it must either be implemented as a complete, tested unit
or broken into compatible intermediate stages.

Experimental work should be isolated so that unsuccessful experiments can be
abandoned without destabilizing the main development line.

A horizon is not a milestone that must be completed before another horizon
begins.

**Progress on one horizon should enable progress on the others, never hold it
hostage.**

## 3. Architectural objective: a microkernel

OrgOS should evolve towards a microkernel architecture.

The intended distinction is between a small privileged kernel implementing
essential system mechanisms and separately executing services responsible for
device management, application facilities and higher-level policy.

### Candidate kernel responsibilities

Subject to design and experimentation, the privileged kernel will eventually
provide mechanisms such as:

- Execution-context and thread management.
- Scheduling.
- Address-space management and memory protection.
- Interprocess communication.
- Interrupt delivery and routing.
- Controlled access to hardware resources.
- Minimal facilities required to bootstrap system services.

The precise division of responsibilities is not yet fixed.

In particular, the placement of memory allocation policy, device-memory
mapping and other services should be evaluated rather than assumed.

### Candidate external services

As the architecture matures, suitable components may include:

- Device drivers.
- USB host and device management.
- MIDI services.
- Display and graphics services.
- Input services.
- Storage and filesystem services.
- Configuration services.
- Application lifecycle management.

Not every component must necessarily become an independent process.

Separation should be justified by protection, fault isolation, reuse, clarity
or other measurable benefits.

### Incremental evolution

The current OrgOS kernel contains drivers and services that may ultimately
execute outside privileged kernel space.

This is acceptable at the present stage.

We should progressively establish the interfaces and mechanisms needed to move
components across protection boundaries without requiring a wholesale rewrite.

Possible intermediate steps include:

1. Clarifying existing module and resource ownership boundaries.
2. Separating mechanism from policy.
3. Defining stable service interfaces.
4. Introducing independent execution contexts.
5. Implementing appropriate IPC mechanisms.
6. Establishing address-space isolation.
7. Migrating selected services out of privileged execution.
8. Measuring the resulting complexity, latency and reliability.

These are possible areas of work, not an obligatory implementation sequence.

### What constitutes a microkernel

Good modular organization is necessary but not sufficient.

A system whose drivers are separate C files but all execute with unrestricted
kernel privileges is not thereby a microkernel.

The architectural goal requires meaningful execution and protection
boundaries, explicit resource authority and communication mechanisms that
support independently executing components.

### Performance and practicality

The architecture must remain appropriate for a Raspberry Pi 4B and its
applications.

IPC overhead, interrupt latency, scheduling behaviour and the cost of
protection boundaries should be evaluated empirically.

The microkernel objective should guide architectural decisions without
becoming an excuse for premature complexity.

## 4. Horizon I — The organ-console application

The first application is a touchscreen control surface for a Hauptwerk-based
organ.

The planned hardware includes:

- Raspberry Pi 4B.
- 9.3-inch, 1600 × 600 HDMI touchscreen.
- USB capacitive touch interface.
- CME U2MIDI Pro.
- A separate Hauptwerk computer.

The physical console includes keyboards, drawstops, rocker tabs, pistons and
expression pedals, much of it using midi-hardware.com devices, with some
custom-built components.

OrgOS supplements these physical controls with configurable virtual stops and
other MIDI controls.

### Registration ownership

Hauptwerk remains authoritative for registration and combination memory.

OrgOS sends MIDI messages requesting stop changes and receives messages
describing changes made elsewhere, including through physical pistons.

Bidirectional MIDI synchronization is therefore essential.

The application's displayed state must not assume that an outgoing MIDI
message guarantees the external state has changed.

### Configuration-driven operation

The touchscreen interface will be described by configuration data loaded from
the SD card.

Configuration should ultimately define:

- Screens and navigation.
- Control placement and appearance.
- Labels and visual states.
- Outgoing MIDI messages.
- Incoming MIDI state mappings.
- Startup and application settings.

The application must be configurable without recompiling OrgOS.

Initially, use a straightforward human-editable format. More sophisticated
configuration capabilities should follow demonstrated requirements.

### Principal outstanding work

- HDMI display initialization.
- Basic 2D rendering and text.
- USB touchscreen support.
- Input-event processing.
- Elementary graphical control framework.
- SD-card configuration loading.
- Configuration parsing and validation.
- Graphical control integration with the MIDI APIs.
- Incoming MIDI synchronization.
- Full integration with the organ console and Hauptwerk.

**Horizon I milestone:** OrgOS boots into a functioning configuration-driven
touchscreen MIDI controller.

Where practical, the graphical application should use interfaces compatible
with the intended microkernel direction, even if its first implementation
executes within the present kernel.

It must not depend unnecessarily on privileged access to low-level hardware.

## 5. Horizon II — Operating-system architecture

This horizon develops the mechanisms and internal organization needed to
transform the existing implementation into a maintainable microkernel-based
system.

Potential work includes:

- Execution contexts and scheduling.
- Extend the fixed-address higher-half kernel and explicitly owned EL0
  processes into a working process/address-space model. Executables may initially
  use fixed virtual addresses.
- Privilege levels and protected address spaces.
- IPC and service discovery.
- Resource handles and capabilities.
- Memory allocation and mapping services.
- Interrupt routing across protection boundaries.
- Driver isolation.
- Service lifecycle and restart mechanisms.
- Fault reporting and recovery.
- Consistent hardware-driver interfaces.
- Improved separation between applications, services and kernel mechanisms.

A useful architectural experiment may be pursued even if no current organ-
controller feature requires it, provided it is bounded, independently testable
and does not obstruct other development horizons.

### Existing implementation

OrgOS provides the following working infrastructure:

- Core-0 AArch64 bootstrap and fixed higher-half EL1 execution.
- Permanent high exception vectors and kernel stack.
- Recoverable diagnostic traps and owned EL0 fault containment.
- Configurable process capacity with allocator-backed user-only TTBR0
  roots, per-instance writable data/BSS and stacks, canonical image
  association and exact lifetime references. Immutable image backing is
  shared between instances of the same catalogue entry.
- Workload-specific controlled copies and an EL0 system-call ABI with NOP,
  trusted caller identification, IPC_CALL and normal APPLICATION EXIT,
  dispatched in foreground EL1 with retained signed completion status.
- Bounded copied IPC to static kernel-owned EL1 endpoints, with diagnostic
  echo, raw console I/O, numeric uptime, memory/system information and
  structured USB/lower MIDI observations. Restricted observations use the
  independent live instance-bound low-level observation grant.
  USB enumeration, MIDI attachment and MSI servicing policy each require
  an independent live instance-bound grant;
  terminal ownership authorizes only console I/O.
- Firmware Device Tree processing and private relocation.
- Memory discovery, persistent TTBR1 kernel mappings and page allocation.
- DMA allocation and cache synchronization.
- BCM2711 PCIe support.
- VL805 xHCI support.
- USB hub management and device lifecycle.
- Supported USB-MIDI input and output.
- MIDI parsing, logical ports and ownership.
- Interrupt handling, including MSI.
- UART diagnostics.
- On-device functional diagnostics and synthetic self-tests.

Kernel code, data, drivers and service implementations execute at EL1 in
the higher half. The idle lower root is empty. User contexts run fixed
assembly diagnostics or an independently linked ordinary C application
(diagnostic or console) through trusted admission. Fixed assembly procedures
are development-only. Trusted automatic supervision and fixed procedures
consume native admission, syscall service, lifetime and evidence APIs.
EL0 MIDI clients use structured public services; they do not execute native
driver code or isolated service processes.
There is no scheduler, preemption, general executable loader or protected
driver/service process. IPC endpoints execute at EL1. C modules and MIDI
handle checks are interfaces within that privileged environment.

The [console guide](console.md) describes recovery and application commands.
The [development catalogue](development-diagnostics.md) describes isolated
fixed diagnostic procedures. The
[build guide](testing.md) separates image validation from physical device
operation.

This infrastructure is an asset to preserve, not something to discard simply
because the final architecture will differ.

It is not necessary to preserve compatibility, but controlled replacement is
to be preferred over broad rewrites.

### EL0 applications

The interactive EL0 console uses the context, controlled-copy,
syscall and IPC interfaces. The environment provides code/constants placement,
private data and stack layout, C startup and ABI wrappers, and an explicit
application-lifecycle contract. Static capacities are 128 KiB executable,
32 KiB constants and 16 KiB private writable storage per application, with
a separate 4 KiB stack. Only occupied immutable pages are mapped. The
static application environment supplies reusable C
startup for int main(void), fundamental freestanding headers, four memory
functions, typed syscall/IPC wrappers and normal completion through EXIT.
The embedded diagnostic application uses ordinary C startup and the public
runtime. It is selected at build time and admitted explicitly; there is no
general executable loader or application manager. Normal APPLICATION
termination uses EXIT and retains a signed completion status. The console
selection is the default and starts automatically with explicit trusted
grants, bounded ASCII line editing and batched public console I/O. Exit,
Ctrl-D and restart complete an instance; the trusted supervisor waits for
authoritative cleanup before admitting a fresh one. Completed lines are
tokenised and dispatched synchronously within EL0 for local help, literal
echo, context identification, structured
uptime and USB automatic-enumeration status observations, and normal exit.
Time and USB endpoints return structured results through reusable
clients; presentation remains in EL0. A separate context/instance-bound USB
policy grant, requested
explicitly at trusted launch, permits on/off without granting general
administrative privilege. Policy persists beyond application lifetime;
read-only calls need no grant. Public MIDI event and SysEx I/O use owner-scoped endpoint 7 calls.
Memory endpoint 5 supplies cached startup observations, immutable firmware
and processed inventories, and live MMU/page accounting through a reusable
client. The EL0 `memory`, `fdt memory`, `physmem` and `page` commands replace
their ordinary EL1 observation paths. Aggregates are public to applications;
address-bearing records require an independent live observation grant.
Mailbox refresh and physical memory access are not service operations.
System endpoint 6 supplies cached FDT/DMA metadata, public cache/IRQ/context/
terminal/mapping/PCIe summaries and authorized raw observations. Independent
instance-bound grants control deferred IRQ observation and global MMU audit
start/stop. Corresponding command presentation runs in EL0; allocator,
mapping, context execution and physical MSI diagnostics remain in EL1.
System observation performs no intentional hardware wait or live mailbox
transaction; services still execute synchronously at EL1.
USB endpoint 4 also adopts bounded per-port hardware requests under a
separate live USB hardware grant. Enumeration, recovery and live port
refresh execute through the existing USB foreground owner after IPC claim
release. Retained IDs, partial outcomes and explicit acknowledgement keep
application presentation separate from subsystem responsibility. Queued
work cancels on requester death; started work stays USB-owned. Synchronous
EL1 control/command waits remain application-latency debt; deferral is not a
nonblocking hardware implementation. See
[USB requests](usb-hardware-requests.md).
MIDI endpoint 7 supplies public logical definitions, independent authorized
provisioning, non-consuming binding observations and instance-owned opens.
A fixed trusted table keeps native handles private and original generations
pinned; public IDs never repeat in a boot. Cleanup participates in reset and
replacement barriers, while accepted output stays subsystem-owned. Public event, short-message and SysEx calls retain exact native ownership
and partial-acceptance semantics. A fixed session table cancels original
claims before permissions close on application death. Verifier and generator
policy run in bounded EL0 application cycles. Native setup frontends are
removed; fixed transport procedures are isolated in development firmware. See [MIDI resources](midi-resources.md),
[MIDI I/O](midi-io.md) and [application work](midi-work.md).
Application-independent instance lifetime management revokes permission at
EXIT, contained fault or trusted cancellation. Resource reclamation is
separate: reset and replacement retain the old identity, evidence and
backing until explicit subsystem cleanup completes. Terminal receive-epoch
handover participates in that barrier. The console consumes the mechanism;
it does not own it. See [instance lifetime](instance-lifetime.md).
Input is read in batches of up to 32
bytes; a 256-byte line buffer accepts 255 ASCII characters and a 128-byte
presentation buffer coalesces output. Explicit Backspace/DEL correction can
recover from overflow; uncorrected overflow is discarded. Execution performs
at most one entry and applicable syscall service per foreground iteration,
after USB/MIDI service; idle delay applies outside APPLICATION ownership.
A timer watchdog
interrupts and terminates a nontrapping APPLICATION entry, with retained
evidence and normal cleanup barriers. There is no resumable preemption.
Static build selection, finite buffering,
absence of cursor navigation/history and the minimal literal command syntax
remain limits; the terminal endpoint is still an EL1 service.

Ordinary interpretation and presentation run in EL0. Both firmware
selections exclude the former privileged parser, editor, command table and
manual launch/recovery frontends. Trusted boot, fault and panic output
remains independently available. Fixed development procedures use explicit
typed execution contracts and no interactive diagnostic interpreter.

The [raw console endpoint](ipc.md#raw-console-endpoint) supplies bounded
READ/WRITE operations with instance-bound authority and explicit side
effects. Interactive input allows foreground USB/MIDI service opportunities;
its synchronous EL1 handlers never wait for input or FIFO space.
The [current interface constraints](el0-contexts.md#reusing-the-interfaces)
provide the architectural starting point. Scheduling, dynamic loading and
protected service processes are separate architectural decisions.

### Microkernel-oriented design decisions

For new facilities, consider:

- Whether the component conceptually belongs in privileged code.
- What resources it requires.
- Who owns those resources.
- How another execution context could invoke it.
- Which aspects are policy rather than mechanism.
- How failures can be contained.
- Whether its interfaces remain usable after migration.

These considerations should influence design without forcing immediate
implementation of IPC or process isolation.

### Horizon II milestone sequence

The approved direction is incremental; the later execution-model milestones
and their ordering remain provisional.

| Milestone | Objective |
| --- | --- |
| H2.9 | Unprivileged console foundations and representative services |
| H2.10 | Complete console migration, including EL1 interpreter retirement |
| H2.11 | Generalized application and process model |
| H2.12 | Scheduling and execution management |
| H2.13 | Independently executing protected services |

H2.9 establishes application interpretation/presentation, reusable public
clients, structured IPC, authoritative subsystem mechanisms and explicit
resource authority. Automatic supervision consumes native lifetime and
reclamation mechanisms without a privileged interactive recovery path.
Development diagnostics use
trusted fixed build selections and are excluded from production firmware.

H2.10 is one coherent milestone covering operational command migration and
retirement of the ordinary privileged interpreter. Current interfaces and
execution boundaries are described in the [documentation index](README.md),
[console supervision](console-supervisor.md) and
[development procedures](development-diagnostics.md).
The sequence includes:

- Shared formatting/parsing and controlled static application capacity.
- Application-independent lifetime/reclamation and execution interruption.
- Memory/allocator and system/hardware information services.
- USB discovery/status and USB/MIDI administrative controls.
- MIDI logical port discovery, resource ownership, input, output and SysEx.
- Remaining useful operational commands and historical diagnostic review.
- Default console selection, automatic EL0 startup, lifecycle and recovery.
- EL1 interpreter removal, integrated acceptance and architectural closure.

Completion requires ordinary startup into the EL0 console and ordinary
system administration from EL0, useful public USB/MIDI application APIs,
explicit resource ownership/authority, and defined console completion and
fault recovery. Historical diagnostics must be justifiably migrated,
isolated or retired; they are not all automatically migration candidates.
Redundant EL1 handlers should retire progressively after replacement
acceptance and when recovery needs permit. Interpreter retirement is part
of H2.10, not a separate major milestone.

The kernel contains neither an ordinary privileged command registration
table nor an interactive line editor. Essential
privileged bootstrap, exception and panic reporting may remain separately.
Timer-driven application interruption precedes fallback removal. The
mechanism preserves execution evidence separately from watchdog termination
policy, without introducing a scheduler. The
[execution watchdog](execution-watchdog.md) regains control from nontrapping
applications; it does not bound synchronous EL1 hardware work. Console
supervision consumes application-independent lifetime and cleanup
mechanisms. Trusted boot
policy supplies independent live instance-bound administrative grants;
terminal ownership and image identity confer no administration authority.
[Console supervision](console-supervisor.md) defines bounded restart pacing,
failure cutoffs, retained evidence and blocked-cleanup deadlines. Production
never exposes privileged interactive execution on failure.

H2.11 onward, particularly the dependencies among processes, scheduling
and protected service execution, remains provisional. The three horizons
remain independent: Horizon I graphics, touchscreen and configuration work
does not depend on completing this entire Horizon II sequence.

## 6. Horizon III — Wider operating-system capabilities

OrgOS may eventually support applications entirely unrelated to MIDI or
musical instruments.

Potential developments include:

- Introduce position-independent executables, relocation support and
optional address-space randomization, once the executable-loading and
process-management foundations are established.
- Multiple independent applications.
- Broader graphics and input capabilities.
- General-purpose storage services.
- More extensive hardware support.
- Application installation and management.
- More sophisticated service isolation.
- Multi-user operation.
- Security and permission management.
- Additional system interfaces and programming facilities.

These are areas for exploration, not commitments to particular
implementations.

Horizon III can progress independently where a proposed experiment is useful,
bounded and compatible with the work underway elsewhere.

### Possible multi-user model

Should multi-user operation become relevant, investigate a model in which
effective authority depends on both:

- The permissions or capabilities granted to a user.
- The access layer or execution context in which those permissions are
exercised.

The resulting authority should be appropriately constrained by both.

## 7. Existing engineering debt and deferred investigations

Some technical questions remain intentionally unresolved.

These should be documented and revisited without automatically blocking
application or architectural development.

Examples include:

### Firmware-derived DMA ceiling

The allocator uses a fixed 3 GiB ceiling. Deriving it from decoded
firmware `dma-ranges` remains an implementation task. The configured
ceiling must agree with the PCIe translation and installed memory.

### USB-MIDI startup traffic

The CME startup corruption and existing F7/EOX workaround remain an
independent investigation. Preserve the current quirk and capture startup
bytes separately from measured traffic; DMA acceptance does not explain
their cause.

### SuperSpeed USB topology

The current USB implementation supports the established internal-hub USB-MIDI
path.

SuperSpeed topology discovery and enumeration are outstanding.

Do not assume general USB 3.0 device compatibility.

### Additional USB and MIDI hardware testing

More extensive testing with multiple interfaces, ports, cables and
simultaneous devices remains useful.

Prioritize these investigations according to demonstrated need and development
opportunity.

Deferred investigations must distinguish untested behaviour from known
defects.

## 8. Development principles

### Small, complete changes

Prefer narrowly scoped, independently testable work units.

Do not combine unrelated architectural experiments and application changes
unnecessarily.

### Explicit ownership

Memory, DMA buffers, device resources, handles, interrupts and service state
must have clear ownership and lifecycle rules.

This is particularly important for eventual protected execution contexts.

### Mechanism and policy separation

Keep broadly useful system mechanisms separate from the policies of individual
applications.

Avoid embedding organ-specific behaviour in low-level drivers.

### Stable interfaces

Treat existing public interfaces as contracts.

Architectural migration must not casually invalidate consumers or introduce
incomplete cross-subsystem dependencies.

### Observable behaviour

Provide diagnostics sufficient to understand the state of hardware, services
and resources.

Distinguish successful software operations from independently verified
hardware outcomes.

### Evidence-based engineering

Distinguish established hardware behaviour, documented specifications,
hypotheses and experimental results.

Do not conceal unexplained failures behind undocumented workarounds.

### Appropriate licensing

Preserve OrgOS's permissive licensing strategy.

Do not introduce incompatible GPL-derived source code into the implementation.

Maintain upstream notices where adaptation is permitted.

### Practical simplicity

Avoid unnecessary abstractions, frameworks and speculative generality.

Equally, avoid short-term shortcuts that create avoidable obstacles to the
intended microkernel architecture.

## 9. Instructions for Codex

When undertaking OrgOS development:

1. Inspect the latest repository commit and relevant documentation.
2. Identify which horizon the proposed work primarily serves.
3. Define a bounded objective and explicit stopping point.
4. Identify dependencies and possible effects on other horizons.
5. Prefer compatible changes over disruptive redesign.
6. Preserve existing functionality and ownership contracts.
7. Validate changes with the target build and relevant on-device diagnostics.
8. Distinguish build success and synthetic checks from physical validation.
9. Explain architectural implications and unresolved risks.
10. Do not continue into adjacent work without approval.
11. Do not commit or push unless explicitly instructed.

A task may serve more than one horizon. That is desirable when it produces
clean, reusable infrastructure.

However, no task should expand its scope merely because it reveals
opportunities for broader architectural work.

Where an implementation cannot be completed without disruptive, unfinished
dependencies, stop and propose a smaller compatible work unit.

## 10. The destination

The near-term destination is a working touchscreen organ controller.

The architectural destination is a small, capable microkernel operating
system whose drivers and higher-level services can operate through well-
defined, protected interfaces.

The longer-term destination is deliberately open.

These goals are complementary and may be pursued concurrently.

OrgOS should grow through practical applications, architectural
experimentation and carefully bounded engineering work.

**No development horizon is subordinate to another, and none may prevent
progress on the others.**

And, eventually, Doom.

See [public MIDI I/O](midi-io.md) for owner-scoped events, short output,
fixed SysEx sessions, partial acceptance and application-independent native
claim reclamation. Public resource and session IDs never expose native
handles. Target execution and external MIDI delivery require physical
acceptance; host fixtures model context or USB edges.
