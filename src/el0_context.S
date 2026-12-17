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
