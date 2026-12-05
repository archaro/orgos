<!-- SPDX-License-Identifier: MIT -->
# Minimal runtime acceptance

OrgOS supports an independently compiled GNU17 application with
`int main(void)`, kernel-owned initialization, owned freestanding headers,
four memory functions, reusable startup, typed NOP/context/IPC calls and
normal signed EXIT. The ordinary runtime_test application exercises these
together. Acceptance retains the separate register, protection, malformed
argument, IPC transport and lifecycle diagnostics. The two applications
have different roles and are selected at build time, one per firmware.

## Evidence matrix

All facilities below are implemented. The developer has confirmed successful
execution of the final two-image Raspberry Pi acceptance procedure and
committed the runtime implementation. H2.9.2 is closed. Static/native checks
remain distinct from those hardware observations. No specific ordinary-C
EL0 IRQ sample has been individually reported; that evidence is unspecified.

| Facility | Static verification | Native execution | Developer-confirmed Pi evidence |
| --- | --- | --- | --- |
| Fundamental headers | Target types/limits/alignment and dependency closure | Not a native target-header execution claim | Accepted image builds and boots use owned headers |
| Four memory routines | Linked production bodies and actual calls | 17758 exhaustive cases; workload and failure calibration | Ordinary EL0 cases, including overlap and zero lengths |
| Reusable startup | BL main / BL exit / BRK; signed W0 conversion | C call analogue and production EXIT | Negative main return -23 and explicit exit 0; earlier zero return and negative explicit exit |
| Basic wrappers | Bridge/register/result instructions | 151 encoding cases and workload | Real NOP, both trusted IDs and resumed state |
| IPC wrapper | Four ordinary call sites; typed empty arguments | Production wrappers/workload and real kernel transport fixtures | Constants/private/stack echoes, returning error and empty echo |
| Independence and restart | Sole lifecycle owner and bounded sequence | Production runner/dispatcher/IPC and failure calibration | Repeated memory/IPC with restored state and inactive peer |
| Image selection | ELF/layout/dependencies and embedded bytes | Clean/parallel/cached publication tests | Both permanent image identities and diagnostic availability |
| Architectural regressions | Existing raw sites/contracts retained | Context/exit/copy/IPC/map/capacity suites | Acceptance aggregates and physical bidirectional MIDI |
| IRQ during ordinary C | Existing owned-root observer retained | No hardware claim | No individual sample reported; do not infer one from aggregate acceptance |

The [two-image procedure](higher-half-testing.md#ordinary-c-startup-acceptance)
remains the regression procedure. The confirmation above records the accepted
runtime; subsequent changes require their own focused regression checks.
No new Pi result is implied by automated tests. The normal published
firmware is acceptance, and no physical-capacity fixture reinstall is needed.

## Automated checks

From the repository root, after building the normal acceptance image:

```sh
make -j4 APP=acceptance all userspace
for test in application_selection user_image embedded_image generic_image \
  freestanding memory runtime startup runtime_debt \
  application_execution application_exit \
  user_memory context_admission kernel_map boot_guard capacity_build; do
  python3 tests/${test}_test.py || break
done
```

The startup fixture checks clean builds of both permanent selections,
parallel isolated profile builds, standalone validation, unchanged builds,
cached switches in both directions, publication and embedded descriptors.
It retains eight empty-region combinations and signed return extrema.
The native ordinary workload uses production wrappers and separately
compiled memory bodies, with 21 failure calibrations per context. The
trusted-runner fixture uses production lifecycle, dispatcher and IPC/echo
code with simulated transitions and four failure calibrations. These are
native C results, not AArch64 execution or physical IRQ/USB evidence.

## Licensing and boundaries

The runtime, startup, freestanding headers and common memory source retain
OrgOS MIT provenance. Headers derive from language requirements, documented
compiler facilities and the target ABI. No external CRT, C library or
compiler-header implementation is incorporated. Userspace retains -nostdinc,
owned/staged include boundaries and explicit independent link inputs;
common/memory.c produces separate kernel and application objects. No
compiler support archive is linked. The headers and memory subset do not
establish full ISO C library conformance.

This runtime remains a static embedded image with two static contexts,
4 KiB private writable and stack pages, and cooperative foreground service.
There is no dynamic loader, heap, standard streams, general application
manager, scheduler, preemption or console IPC endpoint. Nontrapping C can
starve foreground work; bounded diagnostic returns are not a CPU watchdog.

Console endpoint work remains future H2.9.3 functionality. Runtime closure
does not complete the wider H2.9 horizon or provide protected services.
