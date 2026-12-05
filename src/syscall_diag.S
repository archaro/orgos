#include "syscall_abi.h"
#include "syscall_diag.h"
#include "el0_context_diag.h"

// Finite client: requests are fixed test data seeded by trusted EL1 into
// this context's private backing. No kernel call or frame access at EL0.
.section ".el0.text", "ax"
.global syscall_diag_program
.type syscall_diag_program, %function
syscall_diag_program:
  sub sp, sp, #SYSCALL_DIAG_STACK_BYTES
  str xzr, [sp, #SYSCALL_DIAG_INDEX]
1:
  ldr x0, [sp, #SYSCALL_DIAG_INDEX]
  cmp x0, #SYSCALL_DIAG_CALLS
  b.eq 2f
  mov x1, #SYSCALL_DIAG_ROW_BYTES
  mul x0, x0, x1
  add x1, sp, #SYSCALL_DIAG_TABLE
  add x1, x1, x0
  ldr x8, [x1]
  ldp x2, x3, [x1, #24]
  ldp x4, x5, [x1, #40]
  mov x0, #0xa0000000
  msr nzcv, x0
  ldr x0, [x1, #8]
  ldr x1, [x1, #16]
  svc #SYSCALL_SVC
.global syscall_diag_resume
syscall_diag_resume:
  // Capture EVERY resumed GPR before using any as scratch, including LR.
  stp x0, x1, [sp, #0]
  stp x2, x3, [sp, #16]
  stp x4, x5, [sp, #32]
  stp x6, x7, [sp, #48]
  stp x8, x9, [sp, #64]
  stp x10, x11, [sp, #80]
  stp x12, x13, [sp, #96]
  stp x14, x15, [sp, #112]
  stp x16, x17, [sp, #128]
  stp x18, x19, [sp, #144]
  stp x20, x21, [sp, #160]
  stp x22, x23, [sp, #176]
  stp x24, x25, [sp, #192]
  stp x26, x27, [sp, #208]
  stp x28, x29, [sp, #224]
  str x30, [sp, #240]
  mrs x0, nzcv
  str x0, [sp, #SYSCALL_DIAG_NZCV]
  mov x0, sp
  str x0, [sp, #SYSCALL_DIAG_SP]
  ldr x0, [sp, #SYSCALL_DIAG_INDEX]
  add x0, x0, #1
  str x0, [sp, #SYSCALL_DIAG_INDEX]
  b 1b
2:
  mov x0, #42
  svc #EL0_CONTEXT_EXIT_SVC
.global syscall_diag_exit_resume
syscall_diag_exit_resume:
  brk #0
.size syscall_diag_program, . - syscall_diag_program

// Owned faults, not added diagnostic admission sites.
.global syscall_diag_bad_svc
syscall_diag_bad_svc:
  svc #0x42
.global syscall_diag_bad_svc_resume
syscall_diag_bad_svc_resume:
  brk #0
.global syscall_diag_bad_yield
syscall_diag_bad_yield:
  svc #EL0_CONTEXT_YIELD_SVC
.global syscall_diag_bad_yield_resume
syscall_diag_bad_yield_resume:
  brk #0
.global syscall_diag_bad_exit
syscall_diag_bad_exit:
  svc #EL0_CONTEXT_EXIT_SVC
.global syscall_diag_bad_exit_resume
syscall_diag_bad_exit_resume:
  brk #0
.global syscall_diag_bad_fault
syscall_diag_bad_fault:
  brk #0
