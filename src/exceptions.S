// OrgOS - AArch64 exception vectors, 16 slots of 128 bytes.
// VBAR_EL1 points to this 2 KiB-aligned table. Hardware chooses a group
// by origin/stack, then an offset for synchronous, IRQ, FIQ or SError
// (in that order). Branches leave each slot for an out-of-line handler.
// ELR_EL1 holds the return PC; SPSR_EL1 holds interrupted PSTATE.
// Returning handlers must save GPRs before calling C, even caller-saved
// ones: an exception can interrupt any instruction, not just a C call.
#include "exceptions.h"

.section ".text.exceptions", "ax"
.extern exception_panic
.extern exception_dispatch
.extern exception_sync_entry
.extern exception_irq_entry
.global exception_vectors

// Fatal vectors retain the existing diagnostic path. x0 may be clobbered
// because these paths never resume. .space pads each slot to 128 bytes.
.macro PANIC_VECTOR number
  mov x0, #\number
  b exception_entry
  .space 0x80 - 8
.endm

// B rather than BL preserves the interrupted x30 until SAVE_FRAME.
.macro RETURN_VECTOR target
  b \target
  .space 0x80 - 4
.endm

.balign 2048
exception_vectors:
  // Current EL, SP_EL0: unsupported.
  PANIC_VECTOR 0
  PANIC_VECTOR 1
  PANIC_VECTOR 2
  PANIC_VECTOR 3
  // Current EL, SP_EL1: synchronous and IRQ can return.
  RETURN_VECTOR sync_entry
  RETURN_VECTOR irq_entry
  PANIC_VECTOR 6
  PANIC_VECTOR 7
  // Lower EL AArch64: synchronous traps and IRQs use the same frame.
  RETURN_VECTOR lower_sync_entry
  RETURN_VECTOR lower_irq_entry
  PANIC_VECTOR 10
  PANIC_VECTOR 11
  // Lower EL AArch32 is unsupported.
  PANIC_VECTOR 12
  PANIC_VECTOR 13
  PANIC_VECTOR 14
  PANIC_VECTOR 15

.global exception_vector_table_end
exception_vector_table_end:

exception_entry:
  msr tpidr_el0, xzr // Fatal lower-origin paths also enter C with kernel TP.
  // C arguments: vector, ESR (cause), ELR (PC), FAR (fault VA), SPSR.
  // A panic is terminal; the WFE loop also guards against a C return.
  mrs x1, esr_el1
  mrs x2, elr_el1
  mrs x3, far_el1
  mrs x4, spsr_el1
  bl exception_panic
1:
  wfe
  b 1b

#include "exception_frame.inc"

sync_entry:
  SAVE_FRAME 4
.global exception_sync_observed
exception_sync_observed:
  // x1 is safe scratch only after the common frame saved every GPR.
  // ADR supplies the actual executing high PC for the mapping diagnostic.
  adr x1, exception_sync_observed
  bl exception_sync_entry
  b exception_return

irq_entry:
  SAVE_FRAME 5
.global exception_irq_el1_observed
exception_irq_el1_observed:
  adr x1, exception_irq_el1_observed
  mov x2, xzr
  bl exception_irq_entry
  b exception_return

// Lower-origin frames use SP_EL0 as the recorded interrupted stack.
// C may edit the frame only through the explicitly authorised handlers;
// unrecognised faults take the fatal path rather than reaching ERET.
lower_sync_entry:
  SAVE_FRAME 8, 1
  // Private aligned sidecar; the shared 304-byte frame stays unchanged.
  // Capture opaque user state before any C, and establish kernel TP=0.
  sub sp, sp, #16
  mrs x1, tpidr_el0
  str x1, [sp]
  msr tpidr_el0, xzr
  bl exception_dispatch
  b lower_return

lower_irq_entry:
  SAVE_FRAME 9, 1
.global exception_irq_el0_observed
exception_irq_el0_observed:
  sub sp, sp, #16
  mrs x2, tpidr_el0
  str x2, [sp]
  msr tpidr_el0, xzr
  adr x1, exception_irq_el0_observed
  bl exception_irq_entry

lower_return:
  // Ordinary IRQ/diagnostic return keeps the interrupted opaque value.
  // A trusted EL1 continuation receives zero, never the application's TP.
  ldr x0, [sp, #(16 + EXCEPTION_FRAME_SPSR)]
  tst x0, #0x1f
  ldr x1, [sp]
  csel x1, x1, xzr, eq
  msr tpidr_el0, x1
  add sp, sp, #16

// Recoverable paths restore PC/status from their own frame, not relying
// on system registers surviving the C handler. Do not unmask in handlers.
// Assembly-only tail entry: SP points to a complete saved frame.
// Launchers also branch here with a constructed frame. Never BL here:
// x30 must come from the frame, not a new call. Restore system registers
// while x0/x1 are scratch, then reload every GPR and pop exactly 304 bytes.
// EL1 SP is restored by that balanced pop, not by assigning frame.sp;
// EL0 SP comes from frame.sp_el0. ESR/FAR are not restored.
// ERET uses ELR/SPSR to restore PC, mode, flags and masks atomically;
// RET would use x30 and would not restore interrupted PSTATE.
// ERET also clears the local exclusive monitor (Armv8 context-switch
// support). Reservations never cross this boundary; applications retry.
.global exception_frame_return
exception_frame_return:
exception_return:
  ldr x0, [sp, #EXCEPTION_FRAME_SP_EL0]
  msr sp_el0, x0
  ldp x0, x1, [sp, #EXCEPTION_FRAME_ELR]
  msr elr_el1, x0
  msr spsr_el1, x1
  ldp x0, x1, [sp, #0]
  ldp x2, x3, [sp, #16]
  ldp x4, x5, [sp, #32]
  ldp x6, x7, [sp, #48]
  ldp x8, x9, [sp, #64]
  ldp x10, x11, [sp, #80]
  ldp x12, x13, [sp, #96]
  ldp x14, x15, [sp, #112]
  ldp x16, x17, [sp, #128]
  ldp x18, x19, [sp, #144]
  ldp x20, x21, [sp, #160]
  ldp x22, x23, [sp, #176]
  ldp x24, x25, [sp, #192]
  ldp x26, x27, [sp, #208]
  ldp x28, x29, [sp, #224]
  ldr x30, [sp, #EXCEPTION_FRAME_X30]
  add sp, sp, #EXCEPTION_FRAME_SIZE
  eret

// All handler calls resolve to ordinary high-linked C symbols.
.balign 8
.ltorg
.global exception_vector_code_end
exception_vector_code_end:
