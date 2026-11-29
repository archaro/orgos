// Resume one bounded EL0 context and return to the C caller on yield,
// exit or an authorised diagnostic fault. C selects/validates the context
// and translation root; this file handles register/stack mechanics.
#include "el0_context.h"
#include "exceptions.h"
#include "exception_frame.inc"

.section ".text", "ax"
.global el0_context_switch
.type el0_context_switch, %function
el0_context_switch:
  // Let S be entry SP. Keep the trusted kernel continuation at K=S-304.
  // This is a normal C call, so live ELR/SPSR do not describe its return;
  // replace them with our high resume label and live NZCV/DAIF | EL1h(5).
  SAVE_FRAME 4
  ldr x0, =el0_kernel_context_return
  str x0, [sp, #EXCEPTION_FRAME_ELR]
  mrs x0, nzcv
  mrs x1, daif
  orr x0, x0, x1
  mov x1, #5
  orr x0, x0, x1
  str x0, [sp, #EXCEPTION_FRAME_SPSR]
  mov x0, sp
  // x0 = K on entry to C; returned x0 points to the saved user frame.
  bl el0_context_enter

  // Protect pending ELR/SPSR against IRQ entry until ERET restores DAIF.
  msr daifset, #0xf
  // Copy into temporary frame T=K-304; never pop the persistent C-owned
  // context directly. x1 walks source, x2 destination, x5 counts pairs.
  mov x1, x0
  sub sp, sp, #EXCEPTION_FRAME_SIZE
  mov x2, sp
  mov x5, #(EXCEPTION_FRAME_SIZE / 16)
1:
  ldp x3, x4, [x1], #16
  stp x3, x4, [x2], #16
  subs x5, x5, #1
  b.ne 1b
  // The common return pops this temporary frame, leaving the trusted
  // EL1 continuation on SP_EL1 until the next yield/exit SVC returns it.
  b exception_frame_return
.size el0_context_switch, . - el0_context_switch
.ltorg

// Everything below executes at EL0, with no kernel C calls. Each context
// has private backing mapped at the same stack VA. This 304-byte *user*
// scratch area differs from the exception frame: GPR snapshot 0..247,
// NZCV 248, SP 256, fault target 264, progress 272, guard 280, variant
// 288, original x3 pattern 296. See el0_context.h for the shared offsets.
// C seeds register patterns, x0=0 progress and x1=0 slice count.
.section ".el0.text", "ax"
.global el0_context_program
.type el0_context_program, %function
el0_context_program:
  sub sp, sp, #EL0_CONTEXT_STACK_BYTES
  stp x0, x2, [sp, #EL0_CONTEXT_PROGRESS_OFFSET]
  str x3, [sp, #EL0_CONTEXT_PATTERN_OFFSET]
  str xzr, [sp, #EL0_CONTEXT_VARIANT_OFFSET]
  b el0_context_step

.global el0_context_fault_program
// Variant 1 attempts a kernel physical-address read after its first yield.
el0_context_fault_program:
  sub sp, sp, #EL0_CONTEXT_STACK_BYTES
  stp x0, x2, [sp, #EL0_CONTEXT_PROGRESS_OFFSET]
  str x3, [sp, #EL0_CONTEXT_PATTERN_OFFSET]
  mov x3, #1
  str x3, [sp, #EL0_CONTEXT_VARIANT_OFFSET]
  ldr x3, [sp, #EL0_CONTEXT_PATTERN_OFFSET]
  b el0_context_step

.global el0_context_stack_fault_program
// Variant 2 reads the forbidden stack backing address supplied by EL1.
el0_context_stack_fault_program:
  sub sp, sp, #EL0_CONTEXT_STACK_BYTES
  stp x0, x2, [sp, #EL0_CONTEXT_PROGRESS_OFFSET]
  str x3, [sp, #EL0_CONTEXT_PATTERN_OFFSET]
  mov x3, #2
  str x3, [sp, #EL0_CONTEXT_VARIANT_OFFSET]
  ldr x3, [sp, #EL0_CONTEXT_PATTERN_OFFSET]
  b el0_context_step

el0_context_step:
  // Six slices add 7 each, producing 42. Set known N/C flags (0xa...)
  // and reload x3 before each SVC so C can check the exact saved state.
  // SVC's saved ELR is the following instruction: the resume label below.
  ldr x0, [sp, #EL0_CONTEXT_PROGRESS_OFFSET]
  add x0, x0, #7
  str x0, [sp, #EL0_CONTEXT_PROGRESS_OFFSET]
  add x1, x1, #1
  cmp x1, #EL0_CONTEXT_SLICES
  b.eq el0_context_exit
  mov x3, #0xa0000000
  msr nzcv, x3
  ldr x3, [sp, #EL0_CONTEXT_PATTERN_OFFSET]
  svc #EL0_CONTEXT_YIELD_SVC
.global el0_context_program_resume
el0_context_program_resume:
  // Snapshot EVERY resumed GPR and NZCV before using scratch registers.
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
  mrs x3, nzcv
  str x3, [sp, #248]
  mov x3, sp
  str x3, [sp, #256]
  ldr x3, [sp, #EL0_CONTEXT_VARIANT_OFFSET]
  cbnz x3, el0_context_fault_access
  ldr x3, [sp, #24]
  b el0_context_step

el0_context_fault_access:
  // Named load sites let C match the exact PC, FAR and syndrome. These
  // are deliberately absent low mappings, not high kernel CPU pointers.
  tbnz x3, #1, el0_context_stack_access
  ldr x3, =__kernel_canary_phys
.global el0_context_fault_read
el0_context_fault_read:
  ldr x3, [x3]
  // If the forbidden read unexpectedly succeeds, exit without reporting
  // a contained fault. The fault diagnostic must fail, not loop or hang.
  b el0_context_exit

el0_context_stack_access:
  // EL1 seeded this known target in our private backing before entry.
  // SP is a common VA now: it must never be used to infer context identity.
  ldr x3, [sp, #EL0_CONTEXT_TARGET_OFFSET]
.global el0_context_stack_read
el0_context_stack_read:
  ldr x3, [x3]
  // A missing fault must terminate and fail the diagnostic, never spin.
  b el0_context_exit

el0_context_exit:
  // The exit SVC returns to the saved EL1 continuation, never to this EL0
  // stream. BRK makes an erroneous return fail visibly.
  mov x3, #0xa0000000
  msr nzcv, x3
  ldr x3, [sp, #EL0_CONTEXT_PATTERN_OFFSET]
  svc #EL0_CONTEXT_EXIT_SVC
.global el0_context_exit_resume
el0_context_exit_resume:
  brk #0
.global el0_context_program_end
el0_context_program_end:
.size el0_context_program, . - el0_context_program
