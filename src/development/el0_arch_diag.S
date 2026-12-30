#include "syscall_abi.h"
#include "el0_arch_diag.h"

.section .el0.text, "ax"
.balign 4
.macro ZERO_ARGS
  mov x0, xzr
  mov x1, xzr
  mov x2, xzr
  mov x3, xzr
  mov x4, xzr
  mov x5, xzr
.endm
.global el0_arch_thread
el0_arch_thread:
  mrs x0, tpidr_el0
  cbnz x0, arch_fail
  mrs x0, tpidrro_el0
  cbnz x0, arch_fail
  ZERO_ARGS
  mov x8, #SYSCALL_GET_CONTEXT_ID
  svc #SYSCALL_SVC
  cbnz x0, arch_fail
  mov x19, #0xcafe000000000000
  orr x19, x19, x1
  add x19, x19, #1
  msr tpidr_el0, x19
  sub sp, sp, #16
  str xzr, [sp]
  mov x20, #4
arch_again:
  ldxr x22, [sp]
  ZERO_ARGS
  mov x8, #SYSCALL_NOP
  svc #SYSCALL_SVC
  mrs x0, tpidr_el0
  cmp x0, x19
  b.ne arch_fail
  mrs x0, tpidrro_el0
  cbnz x0, arch_fail
  // ERET cleared the old reservation; a fresh exclusive loop still works.
  stxr w23, x22, [sp]
  cbz w23, arch_fail
arch_retry:
  ldxr x22, [sp]
  add x22, x22, #1
  stxr w23, x22, [sp]
  cbnz w23, arch_retry
  subs x20, x20, #1
  b.ne arch_again
  add sp, sp, #16
  ZERO_ARGS
  b arch_exit
arch_fail:
  ZERO_ARGS
  mov x0, #1
arch_exit:
  mov x8, #SYSCALL_EXIT
  svc #SYSCALL_SVC
  brk #0

// Each fixed 16-byte entry writes an opaque TP, attempts one prohibited
// instruction, then BRKs if hardware unexpectedly permits it. The native
// procedure requires the original instruction's PC and architectural EC.
.macro PROHIBITED instruction:vararg
  ldr x0, =EL0_ARCH_FAULT_TP
  msr tpidr_el0, x0
  \instruction
  brk #0
.endm
.global el0_arch_faults
el0_arch_faults:
  PROHIBITED fadd d0, d0, d0
  PROHIBITED movi v0.16b, #0
  PROHIBITED mrs x0, fpcr
  PROHIBITED msr fpsr, xzr
  PROHIBITED msr daifset, #2
  PROHIBITED mrs x0, cntpct_el0
  PROHIBITED mrs x0, cntvct_el0
  PROHIBITED mrs x0, cntfrq_el0
  PROHIBITED mrs x0, cntp_ctl_el0
  PROHIBITED mrs x0, pmccntr_el0
  PROHIBITED mrs x0, mdccsr_el0
  PROHIBITED msr tpidrro_el0, xzr
.if (. - el0_arch_faults) != EL0_ARCH_FAULT_COUNT * 16
.error "architectural fixture stride/count"
.endif
.ltorg
