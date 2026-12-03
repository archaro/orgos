#include "syscall_abi.h"

// A single real trap establishes production request ownership. The fixed
// transport test examines the completed frame in EL1 and never re-enters.
.section ".el0.text", "ax"
.global ipc_diag_trap
.type ipc_diag_trap, %function
ipc_diag_trap:
  svc #SYSCALL_SVC
.global ipc_diag_after
ipc_diag_after:
  brk #0
.size ipc_diag_trap, . - ipc_diag_trap
