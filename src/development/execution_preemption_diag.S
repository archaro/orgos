#include "execution_preemption_diag.h"
#include "el0_layout.h"

// Two exact instances execute this same immutable page with private backing.
// No SVC during computation. A corrupted invariant BRKs into owned faulting.
.section .el0.text, "ax"
.balign 4
.global execution_preemption_compute, execution_preemption_compute_end
execution_preemption_compute:
  ldr x3, =EL0_APP_DATA_VA
  ldr x4, [x3, #PREEMPT_STARTED]
  cbnz x4, compute_failed // Detect accidental restart, including at the same PC.
  mrs x4, tpidr_el0
  cbnz x4, compute_failed
  mrs x4, tpidrro_el0
  cbnz x4, compute_failed
  ldr x7, [x3, #PREEMPT_SEED]
  msr tpidr_el0, x7
  sub sp, sp, #64
  mvn x6, x7
  stp x7, x6, [sp]
  mov x0, xzr
  mov x1, x7
  stp x0, x1, [sp, #16]
  stp x0, x1, [x3, #PREEMPT_PROGRESS]
  ldr x2, =0x100000001
  .irp reg,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30
  add x\reg, x7, #\reg
  .endr
  mov x4, #1
  str x4, [x3, #PREEMPT_STARTED]
compute_again:
  ldr x4, =EL0_APP_DATA_VA
  cmp x3, x4
  b.ne compute_failed
  ldr x4, =0x100000001
  cmp x2, x4
  b.ne compute_failed
  ldr x7, [x3, #PREEMPT_SEED]
  mrs x4, tpidr_el0
  cmp x4, x7
  b.ne compute_failed
  mrs x4, tpidrro_el0
  cbnz x4, compute_failed
  .irp reg,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30
  add x4, x7, #\reg
  cmp x\reg, x4
  b.ne compute_failed
  .endr
  ldp x4, x5, [sp]
  cmp x4, x7
  b.ne compute_failed
  mvn x6, x7
  cmp x5, x6
  b.ne compute_failed
  ldp x4, x5, [sp, #16]
  cmp x4, x0
  b.ne compute_failed
  cmp x5, x1
  b.ne compute_failed
  ldp x4, x5, [x3, #PREEMPT_PROGRESS]
  cmp x4, x0
  b.ne compute_failed
  cmp x5, x1
  b.ne compute_failed
  // Redundant recurrence modulo 2^64: accumulator = seed + sequence*step.
  // This detects skipped/repeated computation and remains valid on wrap.
  add x0, x0, #1
  add x1, x1, x2
  madd x4, x0, x2, x7
  cmp x4, x1
  b.ne compute_failed
  mov x4, #0xa0000000
  msr nzcv, x4
  nop
  nop
  mrs x5, nzcv
  cmp x5, x4
  b.ne compute_failed
  stp x0, x1, [sp, #16]
  // Publish the pair only after checking this iteration. The foreground
  // reads copied private memory while this exact process is not executing.
  stp x0, x1, [x3, #PREEMPT_PROGRESS]
  b compute_again
compute_failed:
  brk #0x125
execution_preemption_compute_end:
.ltorg
