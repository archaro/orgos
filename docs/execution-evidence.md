# Retained execution evidence

Historical architectural observations are values. They do not own, pin,
resolve or authorize access to a process, image descriptor, translation
root, table page, private backing page or the contents of those pages.
Ordinary processes own allocator-backed factory spaces. Their destruction
and subsequent physical/root/metadata reuse do not extend or reinterpret
historical evidence lifetimes.

## Attribution and capture

`el0_context_capture_execution()` obtains attribution from the active
RUNNING context and its live trusted continuation. It checks the exact
association, selected description and actual TTBR0 before capturing.
The record includes the exact process reference, trusted workload and
execution entry (`resumptions`). A root PA, slot or PC never identifies a
historical process. EL1 has KERNEL ownership. The serial development EL0
launcher supplies SERIAL ownership and its own entry counter, with no
ordinary process reference. An unattributed lower observation remains
uncaptured and cannot pass historical verification.

An APPLICATION image has a 32-byte build digest of the checked image
metadata, including payload/layout and ELF digests. The descriptor and
retained record contain the value, with explicit availability. This is an
identity within the build environment, not a signature or authentication
mechanism. DIAGNOSTIC-workload and SERIAL streams do not claim an
application image. Named APPLICATION fault/watchdog fixtures retain their
admitted image identity; diagnostic geometry and the inspected PC identify
their actual execution site. No image catalogue is implemented.

The value record includes original machine registers, expected root,
private physical extents, application stack/writable/text virtual extents,
diagnostic code range/physical base/executable policy and instruction
mapping evidence. EL1 records copy permanent kernel text/stack geometry.
Expected executable content and PA are separate from inspection success,
actual descriptors, decoded attributes and validation. An inspection can
succeed with an UNMAPPED result. A failed inspection clears its descriptor
and does not manufacture a successful translation or PA. Numeric zero alone
never means unavailable.

User instruction validation requires aligned actual executable content,
the expected PA, PAGE/AP=3, AF, PXN, executable EL0, WB and inner
shareability. EL1 uses privileged executable AP=2/UXN text and AP=0/XN
stack leaves.
Stack evidence separately records SP bounds/alignment, inspection of the
original stack-base leaf and its expected private PA/AP=1/AF/PXN/UXN/WB/
shareability. These observations supplement the existing complete live
mapping audits and entry stack probes; they never replace them.

## IRQ records

There are two records, for EL1h and EL0t. Explicit arming clears them.
Only armed observations inspect mappings. The ordinary unarmed dispatch
path has no additional mapping inspection. An actual watchdog expiry
captures its own timeout evidence regardless of observer arming.

Armed capture occurs before dispatch and before watchdog redirection can
restore idle TTBR0 or clear the active owner. The record preserves the
original frame and machine state.

The execution-evidence member is the single retained source for machine
registers, the trusted continuation and returned registers. Compact IRQ
summaries and paged evidence encode that same snapshot.

Dispatch uses the existing source quiescence and GIC EOI path. Exact
frame/register/VBAR comparisons still make corruption fatal. Only the
subsequent owned watchdog operation can select a different, separately
retained trusted continuation and idle root.

The historical verdict is finalized at capture. It covers vector, mode,
source, accounting, permanent kernel controls/VBAR/handler/stack,
interrupted instruction and stack evidence, dispatch frame preservation,
continuation integrity and expected root restoration. Mapping validation
failure produces a complete but unverified observation. An absent record
has `observed=false`. A spurious delivery has `observed=true`, source 1023,
`complete=false`, `verified=false` and remains armed for a real delivery.
Each attempt has a boot-unique capture sequence; exhaustion disables new
arming rather than reusing an identity. Clear does not reset the sequence.

`kernel_irq_read()` is a locked value copy; false means a null output. It
never invokes a live MMU audit, reinterprets old roots or mutates historical
verification. Live MMU audits remain at execution and service-claim
admission/completion boundaries. They audit current registrations and
may legitimately inspect current user spaces; they are separate from
historical evidence access. A current valid hierarchy is not proof of
any historical mapping.

## Fault, timeout and supervisor retention

Fault and timeout records intrinsically contain original exact process
and entry identity. They capture while the owner and original space still
exist, before restoring idle and clearing execution ownership. The raw
original frame remains separate from the trusted continuation. Finalized
records contain both machine states and the trusted return frame. Timeout
counter observations retain watchdog attribution and the first counter
sample after the checked assembly continuation. IRQ ESR/FAR remain raw IRQ
state; they are never reported as synchronous fault syndromes.

An owned user fault can have an unmapped, non-executable or misaligned PC,
or an invalid SP. Capture records validation failures without reading the
user instruction or stack contents. Such failures do not turn contained
user faults into kernel panics. Ownership, trusted continuation, kernel
mapping and restoration failures retain their existing kernel-failure
semantics. A capture result never authorizes returning to a faulting PC.

Current records remain until reset/replacement. Exact-reference getters
reject replacement instances. The console supervisor copies fault/timeout
records into its single previous-instance record before reset. Signed
exit status, completion/termination reason and recovery policy remain
separate lifecycle values. Replacement and backing scrubbing cannot change
those copies. There is no unbounded history and no retained user pointer.
Normal lifecycle and stack-probe observations are already copied scalar
values; they do not inspect retired tables or backing contents. Fixed
diagnostic oracles may inspect their test-owned backing before teardown
to verify the workload. Expected fault targets/topology are captured at
admission, and retained verdicts contain copied results; those live fixture
checks are separate from historical evidence readers.

## Finalization before destruction

Future space destruction must preserve this ordering:

1. Stop owned execution and timer activity; establish the exact original
   owner and capture all supported original-space observations while the
   description, image metadata and registered tables remain readable.
2. Restore and validate idle execution; copy the trusted continuation and
   returned machine state before clearing the borrowed continuation.
   For timeout, retain the post-assembly counter sample before policy runs.
3. Complete any supervisor previous-instance copy before resetting or
   replacing the source record. Revocation alone is not finalization.
4. Independently satisfy the existing execution, service-claim, resource,
   terminal and DMA reclamation barriers before release or reuse.

No release may be added inside termination/revocation before required
capture/finalization has completed. Historical proof is neither a live
mapping validator nor evidence that a resource is safe to release. Once
these requirements are met, retained records need no user-space lifetime
extension. The [space factory](user-space-factory.md) implements detached
CPU-only space destruction. Ordinary process detach/admission migration
and static reservation retirement remain separate work.

## Interfaces and bounds

System endpoint 6 retains compact IRQ/fault/timeout summaries and adds
`IPC_SYSTEM_EVIDENCE`. It requires ordinary application eligibility and
the existing independent memory-observation grant for all pages, including
GPRs, addresses and machine registers. There is no arbitrary address probe.

The 48-byte request has six u64 values: kind, index, instance, entry,
capture token, page. Kinds select IRQ, current fault, current timeout,
previous console fault or previous console timeout. Index is the IRQ path
or process slot. Process requests require an exact nonzero instance.
Page zero permits entry/token discovery. Later pages must carry its entry
for process records or capture token for IRQ records. Replies repeat all
attribution; a mismatch returns STALE with a zero body. Discard a partial
read on STALE. IRQ tokens also bind incomplete/spurious attempts.

Each reply is exactly 256 bytes: observation header, six attribution words
and 25 scalar evidence words. Six pages expose the schema in
`evidence_abi.h`: owner/identity/flags/geometry, instruction descriptors,
original and returned machine registers, both 38-word frames, and stack
mapping descriptors and diagnostic mapping geometry. Reserved words are
zero. Codecs encode scalars
explicitly; no native structure layout or pointer crosses IPC. The public
client checks lengths, attribution, flags and reserved tail words.

Console `irq`, `process status <slot>` and `supervisor previous` show
captured owner/entry, image identity where applicable and validation
outcomes. A failed inspection has no fabricated translation. The full raw
retained frames are available only through the authorized paged interface.

## Validation and cost

Native fixtures run production capture, owner attribution, fault/timeout,
IRQ observation and supervisor paths with modeled hardware boundaries.
They test EL1, process EL0 and actual serial-launcher attribution;
pre-redirection original versus returned state; invalid PC/SP containment;
failed inspection; absent/spurious/complete/failed records; stale queries;
replacement; and byte-identical history after poisoning source pointers
or reusing root/backing/image associations. Separate actual IRQ-dispatch
fixtures check source/EOI behaviour. IPC tests cover exact multipart
binding, valid zero values, disclosure authority and the 256-byte bound.

Capture uses bounded static retained storage and two software table walks
per user observation (instruction and stack base). An armed watchdog IRQ
and its independent timeout record each capture once. No page contents
are copied and no allocation occurs. A fault or expiry pays this bounded
cost; ordinary unarmed IRQs do not. Compiler stack-usage output covers the
exception and observation call paths; the permanent stack remains 16 KiB.
With the current Cortex-A72/O2 build, individual compiler stack frames are
496 bytes for IRQ entry, 80 for shared capture, 96 for finalization and
1,584 for paged IPC. These exclude callees and are not measured total
stack peaks. Retained execution/IRQ/fault/timeout records occupy
784/1,592/1,096/1,144 bytes respectively. Physical interrupt timing and
exception execution require Pi acceptance.

Permanent high kernel code, vectors, stack, idle root and translation
controls remain execution invariants. Independent execution/service live
audits and the unrelated EL1 synchronous diagnostic still depend on that
permanent infrastructure. Neither uses a retired user root as identity.
