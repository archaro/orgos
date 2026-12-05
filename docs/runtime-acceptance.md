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

All facilities below are implemented. Static and native tests do not imply
that the expanded ordinary workload has executed on the Pi. The developer
has confirmed the preceding startup package's hardware acceptance, including
zero main return, explicit negative exit, independent instances and restart.
The wrapper package also has developer-confirmed hardware acceptance.
Those observations remain distinct from the integrated cases below.

| Facility | Static verification | Native execution | Previously confirmed Pi evidence | New Pi evidence required |
| --- | --- | --- | --- | --- |
| Fundamental headers | Target types/limits/alignment and dependency closure | Not a native target-header execution claim | Accepted builds use owned headers | Expanded image boot |
| Four memory routines | Linked production bodies and actual calls | 17758 exhaustive cases; workload and failure calibration | Prior wrapper buffer preparation/comparison | All four ordinary EL0 cases, including overlap and zero lengths |
| Reusable startup | BL main / BL exit / BRK; signed W0 conversion | C call analogue and production EXIT | Zero main return and explicit negative exit | Negative main return -23 and explicit exit 0 |
| Basic wrappers | Bridge/register/result instructions | 151 encoding cases and workload | Real NOP and both trusted IDs | Expanded resumed-state checks |
| IPC wrapper | Four ordinary call sites; typed empty arguments | Production wrappers/workload and real kernel transport fixtures | Acceptance wrapper echo/error/empty cases | Ordinary constants/private/stack echoes and returning error |
| Independence and restart | Sole lifecycle owner and bounded sequence | Production runner/dispatcher/IPC, peer and failure calibration | Asymmetric instances, direct EXITED restart | Repeated memory/IPC with restored state and inactive peer |
| Image selection | ELF/layout/dependencies and embedded bytes | Disposable clean/parallel/cached publication tests | Both permanent images accepted | Correct identity and availability after switching |
| Architectural regressions | Existing raw sites/contracts retained | Existing context/exit/copy/IPC/map/capacity suites | Acceptance aggregates accepted | Current rebuilt acceptance aggregates and physical MIDI |
| IRQ during ordinary C | Existing owned-root observer retained | No new hardware claim | Keep prior IRQ evidence separate | Actual EL0 sample if obtained; absent sample is outstanding |

The [two-image procedure](higher-half-testing.md#ordinary-c-startup-acceptance)
provides ordered commands and expected results. Closure requires successful
developer execution of that procedure; the new hardware results are pending.
No extra physical-capacity or disposable return-value installation is needed.
The final normal published firmware is acceptance.

## Automated checks

From the repository root, after building the normal acceptance image:

```sh
make -j4 APP=acceptance all userspace
for test in application_selection user_image embedded_image generic_image \
  freestanding memory runtime startup application_execution application_exit \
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
