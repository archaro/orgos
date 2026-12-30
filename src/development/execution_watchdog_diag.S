#include "el0_arch_diag.h"
.section .el0.text, "ax"
.balign 4
.global execution_watchdog_spin, execution_watchdog_spin_loop
execution_watchdog_spin:
  ldr x0, =EL0_ARCH_WATCHDOG_TP
  msr tpidr_el0, x0
  // Immutable named fixture. Normal application admission never selects it.
  // Every GPR and NZCV has a fixed value; no voluntary trap can end the loop.
  .irp reg,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30
  mov x\reg, #(0x4100 + \reg)
  .endr
  cmp x0, x0
execution_watchdog_spin_loop:
  b execution_watchdog_spin_loop

#include "syscall_abi.h"
.balign 4
.global console_completion_fixture
console_completion_fixture:
  mov x0, #0
  mov x1, #0
  mov x2, #0
  mov x3, #0
  mov x4, #0
  mov x5, #0
  mov x8, #SYSCALL_EXIT
  svc #SYSCALL_SVC
  brk #0
