# EL0 IPC integration diagnostic

The fixed `DIAG=ipc-integration` procedure runs finite EL0 clients through
the production echo
endpoint, syscall suspension, foreground dispatch and explicit resumption.
The clients use independent private backing and check returned data and
execution state. Endpoints execute at EL1; the procedure does not provide
communication between independently scheduled processes.

Both context slots must be EMPTY with healthy idle mappings. Existing
workloads and retained results cause refusal. The procedure owns only its
admitted contexts, releases service claims before reset and restores idle
mappings. Earlier failures remain failures after cleanup. Production kernel
invariant failures are fatal and are not caught by the diagnostic.

The fixed procedure reports scenario and aggregate outcomes. It does not
establish physical USB or MIDI delivery. See the [console
reference](console.md) for other current diagnostics and their ownership
requirements.
