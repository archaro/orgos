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
or broken into independently buildable intermediate stages.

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

Subject to design and experimentation, the intended kernel responsibilities
include:

- Execution-context and thread management.
- Scheduling.
- Address-space management and memory protection.
- Interprocess communication.
- Interrupt delivery and routing.
- Controlled access to hardware resources.
- Minimal facilities required to bootstrap system services.

Protected application contexts, address-space isolation, copied IPC and
instance-bound resource authority already exist. Scheduling and communication
between independently executing protected services remain outstanding.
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

The protected application, memory-ownership and copied-IPC foundations are
implemented. Further evolution can build on them through:

1. Scheduling and execution management for the existing process model.
2. Communication and discovery between protected service processes.
3. Controlled delegation of device, memory and interrupt authority.
4. Moving selected drivers/services across protection boundaries.
5. Service supervision and recovery using the existing lifetime mechanisms.
6. Measuring complexity, latency and reliability as these boundaries change.

These are areas of remaining work, not an obligatory implementation sequence.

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

The target hardware configuration includes:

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
- Touch-input event processing and delivery to graphical controls.
- Elementary graphical control framework.
- SD-card configuration loading.
- Configuration parsing and validation.
- Graphical control integration with the MIDI APIs.
- Reconciliation of Hauptwerk registration state with graphical controls.
- Full integration with the organ console and Hauptwerk.

Bidirectional MIDI transport, logical resources and streamed SysEx are
already implemented. The remaining synchronization work is the organ
application's state model and incoming MIDI-to-control mappings.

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

### Implemented foundations

The current implementation provides:

- Core-0 AArch64 bootstrap, higher-half EL1 execution, permanent exception
  vectors, FDT relocation and RAM discovery.
- Kernel mappings, page allocation, DMA ownership/cache synchronization,
  interrupt handling, PCIe and the supported VL805/internal-hub USB path.
- A bounded catalogue of independently linked immutable application images.
- Configurable process capacity, normally four, with multiple same-image or
  mixed-image instances at identical virtual addresses. Each owns allocated
  writable storage, stack and translation tables; equal images share immutable
  backing.
- Exact process references and transactional creation, with termination,
  foreground resource reclamation and destruction as distinct operations.
  Ordinary applications are admitted STAGED and require exact trusted launch
  before ordinary round-robin dispatch; architectural diagnostic workloads remain distinct.
  Safe root/backing reuse preserves the attribution of captured evidence.
- Controlled user-memory copies, a syscall ABI, ordinary C startup and
  freestanding runtime clients, including signed normal completion via EXIT.
- Voluntary yield and claim-free absolute-uptime sleep, with process-owned
  waits and bounded foreground wakeup before ordinary round-robin selection.
- Bounded terminal/MIDI input readiness waits with optional deadlines; the
  console blocks between input/presentation and independent local MIDI work.
- Bounded copied IPC to static EL1 echo, console, time, USB, memory, system
  and MIDI endpoints, with independent instance-bound administrative grants.
- A protected EL0 console with editing, parsing, operational commands,
  structured observations and automatic fresh-instance recovery. Supervision
  consumes the general process/lifetime mechanisms.
- Timer-driven containment of nontrapping applications, retained IRQ/fault/
  timeout evidence, and cleanup barriers that prevent unsafe reuse.
- Native and EL0 MIDI APIs for provisioned logical ports, owned input/output
  resources, event streams, short messages, SysEx, verification and generation.
- Persistent xHCI command/EP0 operations with exact references, copied results
  and retained ownership after uncertain completion.
- Fixed development diagnostics isolated from production firmware, plus a
  focused suite covering current functionality.

These are working foundations to preserve. The
[documentation index](README.md) describes their current interfaces;
[process ownership](el0-contexts.md), [IPC](ipc.md),
[instance lifetime](instance-lifetime.md),
[console supervision](console-supervisor.md) and
[USB requests](usb-hardware-requests.md) define the principal boundaries.

### Outstanding architectural work

Normal execution is a serial foreground loop with automatic round-robin
selection of explicitly admitted and launched applications. Drivers and service
endpoints execute at EL1. The current IPC transports application requests to
those handlers; it does not yet
communicate between independently executing protected services.

Remaining work includes:

- Protected service-to-service IPC, discovery and service bootstrap.
- Controlled device-memory access, interrupt delivery and resource-authority
  delegation across protection boundaries.
- Moving selected drivers and services into protected execution, with
  lifecycle, supervision and recovery policies for those services.
- Extending allocation/mapping interfaces where protected services or ordinary
  applications need capabilities beyond the current trusted mechanisms and
  observation APIs.
- General application admission/management beyond the fixed console policy
  and trusted dispatch, and executable loading beyond the embedded catalogue
  when required.
- Reducing synchronous EL1 USB work using the existing persistent transport
  foundation; its remaining callers are described under engineering debt.

The existing process model, memory isolation, public MIDI resources and
console lifecycle are not outstanding foundations. Their extension should
preserve exact identity, independent authority, bounded ownership and safe
reclamation rather than introduce duplicate infrastructure.

### Microkernel-oriented design decisions

For new facilities, consider:

- Whether the component conceptually belongs in privileged code.
- What resources it requires and who owns them.
- How another execution context could invoke it.
- Which aspects are policy rather than mechanism.
- How failures can be contained and resources safely reclaimed.
- Whether the interface can cross its intended protection boundary.

A useful architectural experiment may be pursued without an immediate organ-
controller requirement, provided it is bounded, independently testable and
leaves the existing system operational. Existing application IPC/protection
is the starting point; each additional service boundary needs its own
justification.

### Next Horizon II milestones

The generalized application/process foundation is implemented. The remaining
execution-model milestones are:

| Milestone | Objective |
| --- | --- |
| H2.12 | Scheduling and execution management |
| H2.13 | Resumable runtime USB operations and responsiveness |
| H2.14 | Independently executing protected services |

H2.12 has separated staged admission from explicit launch and introduced
foreground round-robin scheduling, resumable timer quanta and independent
console supervision with a cumulative fatal execution policy.
Blocking remains outstanding. H2.13 addresses the
remaining synchronous runtime USB callers: until then, EL1 waits limit
foreground responsiveness even with future application scheduling. H2.14 builds
on execution management for independently executing services. The scheduled
application pool does not yet provide protected driver services.

The three horizons remain independent. Horizon I graphics, touch input and
configuration work need not wait for the whole Horizon II sequence.

## 6. Horizon III — Wider operating-system capabilities

OrgOS may eventually support applications entirely unrelated to MIDI or
musical instruments.

Potential developments include:

- Position-independent executables, relocation and optional address-space
  randomization, building on the existing process model once executable
  loading is available.
- A broader application ecosystem beyond the fixed embedded catalogue.
- Broader graphics and input capabilities.
- General-purpose storage services.
- More extensive hardware support.
- Runtime application installation and management.
- More sophisticated service isolation.
- Multi-user operation.
- User identities and permission policy beyond current instance grants.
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

DMA allocation uses a fixed 3 GiB ceiling. Deriving it from decoded
firmware `dma-ranges` remains an implementation task. The configured
ceiling must agree with the PCIe translation and installed memory.

### Synchronous USB callers

Persistent xHCI command and EP0 start/poll/reap operations are implemented.
Boot, device setup, hub maintenance, enumeration and lifecycle callers still
use blocking adapters or explicit delays. Deferred application requests
release their IPC claim before hardware work, but that work can still stall
ordinary foreground USB/MIDI and application servicing. The EL0 execution
watchdog does not bound EL1 waits.

Remaining runtime work is to retain caller stage state and return between
command/control completion, debounce/reset deadlines, descriptor/configuration
steps, Stop Endpoint/Disable Slot and MIDI startup settling. Automatic work,
explicit requests and lifecycle cleanup must share native ownership and
bounded selection opportunities. Each continuation must validate its original
connection/record/generation and requester authority where applicable;
revocation or timeout must not authorize uncertain DMA reuse.

This refactor remains deferred. Bootstrap-only waits can be considered
separately from runtime responsiveness. Further work must preserve the single
foreground event consumer, copied results, no speculative retries and safe
retirement gates. It does not require a generic asynchronous IPC framework.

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

### Broader USB and MIDI coverage

The established Pi/internal-hub MIDI path is working. Support and validation
for additional interfaces, ports, cables and simultaneous-device arrangements
would extend that coverage.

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

### Coherent interfaces

Preserve behaviour and ownership contracts while interfaces evolve. OrgOS
is unreleased: compatibility with previous development versions is not
required. Update affected interfaces and consumers together rather than
retaining obsolete compatibility paths or unfinished subsystem dependencies.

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
5. Update changed interfaces and their consumers as a complete unit.
6. Preserve existing functionality and ownership contracts.
7. Validate changed behavior and affected dependencies with appropriate builds,
   focused tests and hardware evidence. Do not require every API, unchanged
   internal diagnostic, build combination or the full suite for each work unit.
8. Distinguish build success and synthetic checks from physical validation.
9. Explain architectural implications and unresolved risks.
10. Do not continue into adjacent work without approval.
11. Do not commit or push unless explicitly instructed.

A task may serve more than one horizon. That is desirable when it produces
clean, reusable infrastructure.

However, no task should expand its scope merely because it reveals
opportunities for broader architectural work.

Where an implementation cannot be completed without disruptive, unfinished
dependencies, stop and propose a smaller independently buildable work unit.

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
