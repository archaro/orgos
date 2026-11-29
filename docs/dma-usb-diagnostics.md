# Controlled exact-address USB DMA (H2.7.2)

This privileged foreground diagnostic submits one 1..64-byte Bulk OUT or
Bulk IN transfer through `dma_alloc_at()` memory. It establishes the
mechanism for H2.7.3 integrity testing. It does not establish high-address
hardware integrity. The 3 GiB software ceiling is unchanged.

H2.7.1 fixture validation is **user-verified**: Pi 4B / OrgOS / CME U2MIDI
Pro, Windows desktop / Ubuntu under WSL2 / CME U6MIDI Pro, unprivileged
ALSA RawMIDI using `amidi`, and physical MIDI cables in both directions.
Ordinary MIDI and SysEx have passed in both directions through the
production OrgOS pathway. Startup corruption and the F7 workaround were
observed separately; neither is investigated or changed here.

## Commands

```text
dma usb in <generation> <hex-PA> <1..64>
dma usb out <generation> <hex-PA> <hex-byte>... (1..64 bytes)
dma usb status
dma usb retire <generation>
dma usb test
```

Generation and IN length are decimal. PA and OUT bytes are hexadecimal,
with an optional `0x` prefix. PA must be page-aligned; allocation geometry,
RAM, reservations, ownership, translation and the ceiling are checked by
`dma_alloc_at()` / the page allocator. There is no fallback address.
Malformed syntax, overflow and extra arguments reject the whole command.
The UART line limit is 255 characters; 64 two-digit bytes fit with an
ordinary generation and a 16-digit PA.

There is one diagnostic session system-wide and one transfer per session.
Every successful allocation retains exclusive ownership of **both** bulk
endpoints until generation retirement, even if submission fails or the
transfer completes. A second session requires reclamation of the previous
allocation and a fresh eligible device generation. Rejected starts do not
replace the retained session. `status` describes the latest accepted
allocation, so compare its generation and requested PA with your command.

Use `midi auto off` **before connecting** the target. Disabling automatic
admission does not stop services already attached to a device. Disconnect
and allow normal retirement before reconnecting for diagnostics. Admission
rejects running, stopped or failed production output services, any MIDI
receiver, any started hardware IN stream (including an empty queue),
queued hardware data, pending waiters or an unresolved OUT transfer. It
never drains or discards production traffic to obtain ownership.

Automatic/manual output-service startup, ordinary Bulk OUT submission and
reaping, ordinary IN startup/read, and automatic IN rearming cannot take
the diagnostic endpoints. Turning automatic MIDI back on cannot acquire
this generation. The public `midi.h` API is unchanged.

## Submission, completion and ownership

`usb_dma_diag.c` verifies the active generation, unique slot and physical
connection, successful enumeration and service ownership. `xhci.c`
checks controller and endpoint readiness, then obtains the selected exact
allocation in the existing device data-buffer descriptor. An idle,
CPU-owned ordinary OUT buffer left by enumeration's EOX quirk is released
before exact allocation. Thus a rejected allocation can reduce the idle
ordinary buffer count by one page; it cannot lose queued MIDI traffic.

The CPU fills OUT bytes directly in that allocation, or initialises the
whole IN allocation with byte `0xa5 ^ offset ^ (offset >> 8)`. Existing
`dma_begin_device()` cache maintenance hands off with `DMA_TO_DEVICE` or
`DMA_FROM_DEVICE`. The existing submission helper writes the allocation's
full 64-bit bus address directly into the Normal TRB. No ordinary data
buffer sits between the selected allocation and the controller. Copying
received bytes into a console snapshot happens only after DMA completes.

Status prints requested/actual PA, high CPU VA, translated bus address,
page-rounded extent, requested length, the buffer address **read from the
submitted ring TRB**, TRB identity, event identity/status/code, received and
residual lengths, timeout, CPU/device ownership and reclamation. Require
`Selected allocation / submitted TRB: MATCH`. Zero TRB fields on a failed
submission are not evidence of controller access. `submitted: yes` means
submission only. Pending zero length/residual fields are placeholders;
interpret lengths only with definitive completion evidence.

OUT requires Success, the original TRB identity and zero residual before
reporting COMPLETE. IN accepts Success with zero residual or Short Packet
with residual no greater than the original request. Completion identity
and length are validated before CPU ownership is reacquired. Successful
IN reports received = requested - residual, a copied byte snapshot, and
sentinel mismatch count over **all** bytes from received length to the end
of the allocated page. Expect zero mismatches. A zero-length short packet
is a valid receive; it does not prove the fixture payload arrived.

OUT uses the existing one-second completion deadline. IN reports a timeout
after ten seconds to allow arming before external transmission. Neither
waits in the console or blocks foreground USB service. Timeout changes
status to UNCERTAIN, retains DMA and its completion waiter, and prevents
resubmission. IN can accept a definitive late completion; the timeout flag
stays set. Existing OUT late completion semantics preserve the earlier
failure outcome even if DMA ownership is resolved. Do not retransmit an
uncertain payload automatically.

A failed completion can be definitive while memory remains device-owned:
existing fail-closed recovery deliberately retains those allocations.
`QUARANTINED` means device-owned resources remain after failure,
cancellation or uncertainty; it is not a permission to access/free them.
Dispatch/command faults can block recovery indefinitely. The console
remains bounded; the retained allocation does not become reusable.

## Retirement and restoration

`dma usb retire G` validates the diagnostic generation and arms the
existing lifecycle executor, quiesces its slot and marks the old binding
DISCONNECTING. It does not synchronously wait or claim cancellation has
completed. The executor reconciles completed IN, or verifies Stop Endpoint
and its stopped event for a pending transfer. It then requires confirmed
Disable Slot, retires the receiver, releases DMA, detaches and recycles
the old slot, and re-enables enumeration. No endpoint restart or raw
register manipulation is introduced. Physical unplug uses the same
existing recovery path.

Inspect `usb lifecycle status G`, `usb transfers G`, `usb resources` and
`dma usb status`. A stopped request can report CANCELLED while retaining
device-owned memory until Disable Slot and cleanup succeed. A completion
which races retirement may instead report COMPLETE or FAILED. Release
failure keeps the descriptor; timeout alone never releases it. A failed
Stop/Disable command or dispatch fault retains the session for diagnosis;
do not retry commands to force resource reuse. A cold restart may be
needed when the existing recovery policy cannot establish safety.

`RECLAIMED` records successful release of the selected allocation. It is
separate from the transfer result and from completion of all device
teardown. The last report and CPU-owned received snapshot survive slot
recycling. No late operation retargets a replacement generation. Wait for
lifecycle completion before testing the replacement. Leave `midi auto off`
for another diagnostic, or enable it and reconnect/re-enumerate to restore
ordinary bidirectional service. Reopen application handles on the new
generation. Old handles and diagnostic generation numbers remain stale.

## Development validation (2026-11-29)

`make clean` followed by `make -j4` passed using the existing GNU17 /
AArch64 GNU toolchain, with no compiler warnings. Linker bounds passed.
`git diff --check` passed. The resulting image SHA-256 is:

```text
1584b846e5b28417c5c42cee0b93c2f0ac84cbe22aa008a155e0b1c725fa9272
```

A temporary host harness compiled the completion validator/self-test
extracted from `xhci.c` and the actual `console_args.h` hexadecimal parser.
All 11 completion cases and 11 parser cases passed, including 64-bit
identity, residual bounds, overflow and rejection without cursor changes.
The harness is not a repository test framework and exercises no DMA,
cache, controller, device lifecycle or physical MIDI operation. On-device
synthetic checks and all H2.7.2 physical acceptance remain unexecuted.

## Pi acceptance procedure (not yet executed for H2.7.2)

1. Build with the existing GNU17/AArch64 toolchain:

   ```sh
   make clean
   make -j4
   sha256sum kernel8.img
   ```

   Require no compiler warnings and a successful link. Install the image
   through the established SD procedure and cold boot. Record its hash,
   Pi RAM size, adapter models/firmware and serial log. Require ordinary
   boot, enumeration and console. Confirm ordinary bidirectional MIDI and
   SysEx using the [production procedure](midi-testing.md) first.

2. Inspect the physical inventory and baseline resource accounting:

   ```text
   fdt memory
   physmem
   page
   pci dma
   pci dma test
   dma owner
   dma cache
   dma edge
   dma usb test
   usb test stopout
   usb test faultpaths
   usb test routefault
   usb test disablefault
   usb resources
   usb devices
   usb topology detail
   ```

   Require the existing diagnostics and synthetic checks to pass. `dma usb
   test` validates full-width completion identity, bounded lengths,
   Success/Short Packet residuals and rejection of stopped completions;
   it performs no hardware DMA.

3. With the ordinary receiver still armed, try a diagnostic start against
   its active generation and an inventory-derived low RAM candidate.
   Require ownership rejection, unchanged production queues and continuing
   normal MIDI. An empty receive queue must still reject. Do not proceed
   by clearing queues or stopping the producer to conceal its ownership.

4. Run `midi auto off`, unplug the target, and wait for normal teardown.
   Reconnect; use `usb devices` to obtain the **new** generation G. Do not
   attach a manual MIDI receiver/output service. `usb transfers G` must
   show no started IN stream, pending transfer or active waiter. Record
   `page` and `usb resources` again.

5. Choose a conventional low RAM page P from the current installed-memory
   inventory, above all reserved extents and below 3 GiB. These inspection
   commands do not expose a free-list map: availability is established
   only by successful exact allocation. On unavailable P, select another
   inventory-derived candidate and record the rejection. Never copy a
   hard-coded PA from another image/run.

   Before a valid start, require rejection for an unaligned P+1, a known
   reserved page from `physmem`, an extent outside installed RAM and PA
   `0xc0000000` (the ceiling boundary). Also reject a stale generation,
   zero/65-byte IN lengths, overflowing PA and trailing junk. There must
   be no submission and no substitute allocation. An enumeration OUT
   buffer may be released once as described above; subsequent invalid
   starts must not leak pages. Check `page` and `usb resources`.

6. On Ubuntu, identify the actual RawMIDI input/output ports and retain
   the complete byte stream, including startup artefacts:

   ```sh
   amidi -l
   amidi --help
   amidi -p <U6-input-port> -d -a -c -r h272-out.bin
   ```

   Use the discovered port, not a guessed card number. `-a` preserves
   active sensing and `-c` preserves clock. If this installed version
   lacks `-c`, check its local help/manual and establish an unfiltered
   capture before acceptance. Stop the capture with Ctrl+C only after
   traffic drains. `amidi -t` is an inactivity deadline; it can end before
   a manually issued console command. See the
   [upstream amidi manual][amidi].

7. On OrgOS submit a cable-0, channel-16 CC 102 value 42 event:

   ```text
   dma usb out G P 0b bf 66 2a
   dma usb status
   usb transfers G
   page
   usb resources
   ```

   Substitute G and hexadecimal P; these are placeholders, not literal
   console variables. Require allocated/submitted yes, MATCH, COMPLETE,
   Success code 1, zero residual and CPU ownership, with the allocation
   retained. The peer must observe serial MIDI `bf 66 2a`, **not** the
   four-byte USB-MIDI packet `0b bf 66 2a`. Preserve and explain every
   extra/missing byte, including startup corruption/F7, separately; do
   not filter it into a passing payload. Submission alone cannot pass.

8. Try another start while this allocation is retained; it must reject,
   including attempts to use the selected, now unavailable physical page.
   Run `dma usb retire G`. Inspect status/lifecycle/resources until
   selected memory is RECLAIMED and the old lifecycle completes. Compare
   page/downstream buffer/waiter counts with the disconnected baseline,
   or with a fresh enumerated device in the same service state. Automatic
   re-enumeration can immediately allocate new rings and an EOX buffer;
   those legitimate allocations must be accounted separately.

9. With automatic MIDI still off, obtain replacement generation H and
   repeat inventory/availability selection for an IN page Q. Arm first:

   ```text
   dma usb in H Q 64
   dma usb status
   ```

   Require submitted yes, MATCH, PENDING and device ownership. Within ten
   seconds send from Ubuntu through the opposite physical MIDI cable:

   ```sh
   amidi -p <U6-output-port> -S 'BF 66 2B'
   ```

   Then inspect `dma usb status`. Expect USB-MIDI `0b bf 66 2b`, received
   4/residual 60, Short Packet code 13, CPU ownership and zero sentinel
   mismatches. Preserve any other packetisation, extra bytes or unexpected
   transfer as evidence rather than silently skipping it. A 64-byte/full
   completion is valid only if the actual captured payload explains it.
   Use retirement and a new generation for each further receive.

10. On another fresh generation arm IN with no external sender. Require
    continued console/uptime progress, PENDING initially, and UNCERTAIN /
    timeout / device-owned quarantine after ten seconds. A new start must
    reject without release. Test definitive late input on one session,
    then retirement of an unanswered receive on another; also unplug an
    armed receive. Require verified stop/disable before RECLAIMED, no
    orphan waiter, double release or attachment to a replacement. A real
    hardware/dispatch failure may retain resources permanently; record
    that failure, not a fabricated recovery PASS.

11. Require old diagnostic-generation operations to reject after
    replacement. Confirm page/resource accounting, then run `midi auto
    on` and reconnect if needed. Obtain the new generation, reopen normal
    MIDI handles and repeat ordinary MIDI/SysEx in both directions.
    Retain logs and distinguish build, synthetic checks and physical
    observations. The systematic high-address integrity matrix remains
    H2.7.3 work, regardless of this mechanism's acceptance result.

## Implementation limits

Only the established supported CME endpoint topology, one buffer/page,
one TD and at most 64 bytes are supported. There is no chaining,
scatter/gather, automatic retransmission, concurrent diagnostic session,
or diagnostic endpoint restart. Failed ownership transitions remain
subject to the controller's existing fail-closed policy. This is an EL1
software boundary, not service isolation or an application DMA API.

[amidi]: https://github.com/alsa-project/alsa-utils/blob/master/amidi/amidi.1
