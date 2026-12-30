// Resume one bounded EL0 context and return to the C caller on yield,
// exit or an owned synchronous fault. C selects/validates the context
// and translation root; this file handles register/stack mechanics.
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
  // Capture original DAIF above, then mask before publishing active entry
  // and programming its deadline. ERET restores the admitted EL0 masks.
  msr daifset, #0xf
  // Private output slot, not part of the common exception frame. Kernel C
  // runs with TP=0; install the application's opaque TP only at ERET.
  sub sp, sp, #16
  mov x1, sp
  bl el0_context_enter
  ldr x6, [sp]
  add sp, sp, #16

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
  msr tpidr_el0, x6
  b exception_frame_return
.size el0_context_switch, . - el0_context_switch
.ltorg

// The final SVC replaces its frame with the saved EL1 continuation.
// Popping the trap frame leaves SP=K and ERET arrives here at EL1h.
// This checker is also used by el0_context_switch. Its new snapshot is
// below K, leaving the original trusted register values available above.
// Result bits: 0..30 GPRs, 31 SP, 32 NZCV, 33 DAIF, 34 SP_EL0.
.global el0_kernel_context_return
el0_kernel_context_return:
  // Snapshot the resumed kernel GPRs before using scratch registers. The
  // expected continuation is still immediately above this new frame.
  SAVE_FRAME 4
  // Capture live status: we arrived by ERET, not a new exception.
  mrs x1, nzcv
  mrs x2, daif
  orr x1, x1, x2
  str x1, [sp, #EXCEPTION_FRAME_SPSR]
  mov x0, #0 // Return a kernel-context mismatch mask to C.
  mov x1, #0
  add x5, sp, #EXCEPTION_FRAME_SIZE
  mov x4, #1
// x5 = expected frame K, x1 = register index, x4 = mismatch bit.
// CSEL picks zero on equality or that bit otherwise; OR accumulates it.
1:
  ldr x2, [sp, x1, lsl #3]
  ldr x3, [x5, x1, lsl #3]
  cmp x2, x3
  csel x2, xzr, x4, eq
  orr x0, x0, x2
  add x1, x1, #1
  lsl x4, x4, #1
  cmp x1, #31
  b.ne 1b
  ldr x1, [sp, #EXCEPTION_FRAME_SP]
  ldr x2, [x5, #EXCEPTION_FRAME_SP]
  // Expected resumed SP is K, one frame below the original entry SP.
  sub x2, x2, #EXCEPTION_FRAME_SIZE
  cmp x1, x2
  csel x3, xzr, x4, eq
  orr x0, x0, x3
  lsl x4, x4, #1
  ldr x1, [sp, #EXCEPTION_FRAME_SPSR]
  ldr x2, [x5, #EXCEPTION_FRAME_SPSR]
  eor x1, x1, x2
  tst x1, #0xf0000000
  csel x3, xzr, x4, eq
  orr x0, x0, x3
  lsl x4, x4, #1
  tst x1, #0x3c0
  csel x3, xzr, x4, eq
  orr x0, x0, x3
  lsl x4, x4, #1
  ldr x1, [sp, #EXCEPTION_FRAME_SP_EL0]
  ldr x2, [x5, #EXCEPTION_FRAME_SP_EL0]
  cmp x1, x2
  csel x3, xzr, x4, eq
  orr x0, x0, x3
  // Drop the checker snapshot first; SP now addresses K. Restore the
  // original C callee-saved registers/LR and flags, drop K, then RET.
  // x0 intentionally holds the mismatch mask rather than its old value.
  add sp, sp, #EXCEPTION_FRAME_SIZE
  // Return the diagnostic status using the ordinary C convention.
  ldp x19, x20, [sp, #152]
  ldp x21, x22, [sp, #168]
  ldp x23, x24, [sp, #184]
  ldp x25, x26, [sp, #200]
  ldp x27, x28, [sp, #216]
  ldp x29, x30, [sp, #232]
  ldr x1, [sp, #EXCEPTION_FRAME_SPSR]
  msr nzcv, x1
  add sp, sp, #EXCEPTION_FRAME_SIZE
  ret
