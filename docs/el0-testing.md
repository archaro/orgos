# Serial EL0 diagnostic

The trusted development `DIAG=el0-serial` procedure executes the dedicated low user program with context 0's user-only
TTBR0 root, a private RW/XN stack and shared read-only executable code.
Context 0 must not already own its stack. A READY, YIELDED, SYSCALL or
FAULTED context excludes this serial diagnostic; context 1 has separate
backing.

The procedure has its own exact-site exception policy, separate from ordinary
APPLICATION fault containment and cooperative context diagnostics. Only its
recognized diagnostic traps resume. Unexpected faults remain fatal.
Successful return restores the high EL1 environment and idle TTBR0 while
preserving the existing TTBR1 and exception vectors.

See the [procedure catalogue](development-diagnostics.md) for build/boot
selection and
[context ownership](el0-contexts.md) for the cooperative interface.
