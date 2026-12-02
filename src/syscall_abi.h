#pragma once

// OrgOS AArch64 ABI: svc #0; x8 operation; x0..x5 arguments.
// Return x0 signed status, x1 unsigned result (zero on failure).
// x2..x30, SP_EL0 and saved PSTATE are preserved; ELR already follows SVC.
// Negative statuses occupy the two's-complement 64-bit register encoding.
// These constants are also suitable for preprocessed assembly.
#define SYSCALL_SVC 0
#define SYSCALL_NOP 0
#define SYSCALL_GET_CONTEXT_ID 1
#define SYSCALL_OK 0
#define SYSCALL_ENOSYS (-1)
#define SYSCALL_EINVAL (-2)
