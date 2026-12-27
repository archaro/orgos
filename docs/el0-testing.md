# Serial EL0 diagnostic

The trusted development `DIAG=el0-serial` procedure executes the dedicated
low user program with two allocator-backed scoped diagnostic borrows. One
root supplies the private RW/XN stack and zeroed writable storage; the other
is an explicit translation/isolation witness. Code remains shared and
read-only. The procedure requires idle foreground quiescence. It restores
idle, returns both borrows and destroys both spaces on recoverable paths,
checking exact allocator-baseline restoration. No process is admitted for
this architectural transition test; process-execution diagnostics use the
ordinary lifecycle.

The procedure has its own exact-site exception policy, separate from ordinary
APPLICATION fault containment and cooperative context diagnostics. Only its
recognized diagnostic traps resume. Unexpected faults remain fatal.
Successful return restores the high EL1 environment and idle TTBR0 while
preserving the existing TTBR1 and exception vectors.

See the [procedure catalogue](development-diagnostics.md) for build/boot
selection and
[context ownership](el0-contexts.md) for the cooperative interface.

See [dynamic user-space acceptance](dynamic-user-spaces.md) for builds and
expected results. Native models exercise the actual coordinator and trap
whitelist but do not establish AArch64 register preservation or cache order.
