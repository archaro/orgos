# Serial EL0 diagnostic

`el0` executes the existing dedicated low user program with context 0's
user-only TTBR0 root, a private RW/XN stack at `0x800000000` and a shared
RO executable code page. It returns 42, checks SVC and register/status
preservation, and tests the EL1-only register operation plus memory
isolation. Context 0 must not already own its stack.

This serial diagnostic has its own exact-site exception policy. The
cooperative context mechanism and its separate workload verifier do not
change which serial faults may resume. A ready, yielded, pending-call or
faulted context 0 excludes `el0`; context 1 owns a different backing page.

Expected memory results under the final higher-half architecture:

| Test | Result | ESR |
| --- | --- | --- |
| Read own user stack | Success | No abort |
| Read low kernel-data PA | Exact L2/L3 translation fault | `0x92000006/07` |
| Write user code | L3 permission fault, WnR=1 | `0x9200004f` |
| Execute user stack | L3 instruction permission fault | `0x8200000f` |

The kernel-data target is absent from TTBR0. Its expected level comes
from the linked diagnostic page block, independently of the actual tables:
L3 inside that block, L2 outside. The verifier requires the exact level. The kernel high alias stays
privileged. FAR must match the
exact diagnostic target; the stack execution target is `0x800000000`.
The dispatcher also checks stage, vector, mode, EC, status, direction,
FAR validity and exact fault/resume site. Unexpected faults remain fatal.

The result requires both canaries intact and zero context/kernel
mismatch masks. CPU access to the code canary uses its high RAM alias,
not the empty idle lower root. Successful return restores high EL1 code,
stack and pointers with idle TTBR0 and the same TTBR1/VBAR.

See the complete [cold-boot acceptance procedure](higher-half-testing.md).
