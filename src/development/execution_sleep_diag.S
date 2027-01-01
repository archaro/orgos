#include "execution_preemption_diag.h"
#include "el0_layout.h"
#include "syscall_abi.h"
#include "ipc_abi.h"
#include "time_abi.h"

.section .el0.text, "ax"
.balign 4
.macro SLEEP_ZERO_ARGS
  mov x0, xzr
  mov x1, xzr
  mov x2, xzr
  mov x3, xzr
  mov x4, xzr
  mov x5, xzr
.endm
.macro UPTIME destination
  mov x0, #IPC_ENDPOINT_TIME
  mov x1, #IPC_TIME_GET_UPTIME
  mov x2, xzr
  mov x3, xzr
  add x4, sp, #16
  mov x5, #IPC_TIME_UPTIME_REPLY_SIZE
  mov x8, #SYSCALL_IPC_CALL
  svc #SYSCALL_SVC
  cbnz x0, sleep_failed
  cmp x1, #IPC_TIME_UPTIME_REPLY_SIZE
  b.ne sleep_failed
  ldr \destination, [sp, #16]
.endm
.global execution_sleep_program, execution_sleep_program_end
execution_sleep_program:
  ldr x22, =EL0_APP_DATA_VA
  ldr x4, [x22, #PREEMPT_STARTED]
  cbnz x4, sleep_failed
  mrs x4, tpidr_el0
  cbnz x4, sleep_failed
  ldr x21, [x22, #PREEMPT_SEED]
  msr tpidr_el0, x21
  sub sp, sp, #64
  mov x28, sp
  mvn x4, x21
  stp x21, x4, [sp]
  mov x20, xzr
  stp x20, x21, [x22, #PREEMPT_PROGRESS]
  mov x26, #0xa0000000
  ldr x27, =SLEEP_PERIOD_US
  add x29, x21, #29
  add x30, x21, #30
  mov x4, #1
  str x4, [x22, #PREEMPT_STARTED]
sleep_again:
  UPTIME x19
  ldr x4, =SLEEP_PERIOD_US
  cmp x27, x4
  b.ne sleep_failed
  add x19, x19, x27 // Intentional modulo clock addition; period is below half-range.
  stp x19, x20, [sp, #24]
  SLEEP_ZERO_ARGS
  mov x0, x19
  mov x8, #SYSCALL_SLEEP_UNTIL
  msr nzcv, x26
  svc #SYSCALL_SVC
  mrs x6, nzcv
  cmp x6, x26
  b.ne sleep_failed
  cbnz x0, sleep_failed
  cbnz x1, sleep_failed
  ldp x4, x5, [sp, #24]
  cmp x4, x19
  b.ne sleep_failed
  cmp x5, x20
  b.ne sleep_failed
  mov x4, sp
  cmp x4, x28
  b.ne sleep_failed
  ldp x4, x5, [sp]
  cmp x4, x21
  b.ne sleep_failed
  mvn x4, x21
  cmp x5, x4
  b.ne sleep_failed
  mrs x4, tpidr_el0
  cmp x4, x21
  b.ne sleep_failed
  mrs x4, tpidrro_el0
  cbnz x4, sleep_failed
  add x4, x21, #29
  cmp x29, x4
  b.ne sleep_failed
  add x4, x21, #30
  cmp x30, x4
  b.ne sleep_failed
  UPTIME x25
  sub x4, x25, x19
  tbnz x4, #63, sleep_failed // Returned uptime must be at/after the deadline.
  stp x19, x25, [x22, #SLEEP_LAST_DEADLINE]
  add x20, x20, #1
  add x23, x21, x20
  stp x20, x23, [x22, #PREEMPT_PROGRESS]
  // Explicit voluntary yield uses the existing validated NOP operation.
  SLEEP_ZERO_ARGS
  mov x8, #SYSCALL_NOP
  svc #SYSCALL_SVC
  cbnz x0, sleep_failed
  b sleep_again
sleep_failed:
  brk #0x126
execution_sleep_program_end:
.ltorg
