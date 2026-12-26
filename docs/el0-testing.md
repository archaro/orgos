# Serial EL0 diagnostic

The trusted development `DIAG=el0-serial` procedure executes the dedicated
low user program with a permanently linked development TTBR0 root, private
RW/XN stack and shared read-only executable code. It requires foreground
quiescence. Its backing is independent of all allocator-backed processes;
suspended and terminated processes keep their own pages throughout.

The procedure has its own exact-site exception policy, separate from ordinary
APPLICATION fault containment and cooperative context diagnostics. Only its
recognized diagnostic traps resume. Unexpected faults remain fatal.
Successful return restores the high EL1 environment and idle TTBR0 while
preserving the existing TTBR1 and exception vectors.

See the [procedure catalogue](development-diagnostics.md) for build/boot
selection and
[context ownership](el0-contexts.md) for the cooperative interface.
