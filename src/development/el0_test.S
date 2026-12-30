// The kernel wrapper and EL0 payload deliberately occupy different pages.
// High code uses the C ABI: x0 is the return value, x19..x29 and the
// caller's x30 must survive. EL0 trap tests demand all x0..x30 survive.
// ERET transfers via ELR/SPSR; the final RET transfers via the saved x30.
#include "el0_test.h"
#include "el0_layout.h"
#include "exceptions.h"
#include "exception_frame.inc"

.section ".text", "ax"
.global el0_test_enter
.type el0_test_enter, %function
el0_test_enter:
  // For entry SP=S, the saved continuation K lives at S-304. Replace the
  // hardware ELR/SPSR snapshot with our own label and live status because
  // this launcher was called normally, not entered through a vector.
  // Keep a complete EL1 continuation on its private stack. EL0 traps
  // allocate their frames below this; neither stack is switched in C.
  SAVE_FRAME 4
  ldr x0, =el0_kernel_context_return
  str x0, [sp, #EXCEPTION_FRAME_ELR]
  mrs x0, nzcv
  mrs x1, daif
  orr x0, x0, x1
  mov x1, #5
  orr x0, x0, x1 // EL1h continuation, original masks and flags.
  str x0, [sp, #EXCEPTION_FRAME_SPSR]
  mov x0, sp
  msr daifset, #0xf
  bl el0_test_begin

  // Protect ELR/SPSR setup: an IRQ here would overwrite the pending
  // exception-return state. ERET restores the original masks at EL0.
  msr daifset, #0xf
  ldr x0, =EL0_STACK_TOP
  msr sp_el0, x0
  ldr x0, =el0_test_entry
  msr elr_el1, x0
  // Preserve incoming DAIF masks while running the bounded EL0 payload.
  // IRQs may interrupt EL0 through vector 9 and return normally.
  ldr x0, [sp, #EXCEPTION_FRAME_SPSR]
  and x0, x0, #0x3c0
  msr spsr_el1, x0 // EL0t, AArch64, initially clear NZCV.
  msr tpidr_el0, xzr // A fresh serial diagnostic has no inherited TP.
  eret

.size el0_test_enter, . - el0_test_enter
.ltorg

// A bounded fallback if stack execution were unexpectedly permitted.
// The page stays XN. Synchronise this one aligned instruction so a stale
// I-cache line cannot obscure a missing execute permission fault.
.global el0_test_prepare_stack
.type el0_test_prepare_stack, %function
el0_test_prepare_stack:
  // x0 is the trusted kernel alias; x1 is the fixed execution VA.
  // Arm DDI0601 DC CVAU/IC IVAU: clean via the write alias and invalidate
  // via the execution VA. The root already maps both to the same PA.
  adr x2, el0_test_stack_instruction
  ldr w2, [x2]
  str w2, [x0]
  // Clean the data write to the point of unification, wait, invalidate
  // the instruction alias, wait, then synchronise instruction fetching.
  // Cache maintenance makes bytes visible; it does not grant execute.
  dc cvau, x0
  dsb ish
  ic ivau, x1
  dsb ish
  isb
  ret
el0_test_stack_instruction:
  br x12
.size el0_test_prepare_stack, . - el0_test_prepare_stack

.section ".el0.text", "ax"
// MOVZ starts a value; MOVK replaces one 16-bit lane while keeping others.
// Patterns exercise all 64 bits and identify swapped/truncated registers.
.macro SEED reg, low
  movz \reg, #\low
  movk \reg, #0x1234, lsl #16
  movk \reg, #0x5678, lsl #32
  movk \reg, #0x9abc, lsl #48
.endm

.global el0_test_entry
.type el0_test_entry, %function
el0_test_entry:
  // Fixed diagnostic addresses only; no C runtime dependencies.
  SEED x0, 256
  SEED x1, 257
  SEED x2, 258
  SEED x3, 259
  SEED x4, 260
  SEED x5, 261
  SEED x6, 262
  SEED x7, 263
  SEED x8, 264
  SEED x9, 265
  SEED x10, 266
  SEED x11, 267
  SEED x12, 268
  SEED x13, 269
  SEED x14, 270
  SEED x15, 271
  SEED x16, 272
  SEED x17, 273
  SEED x18, 274
  SEED x19, 275
  SEED x20, 276
  SEED x21, 277
  SEED x22, 278
  SEED x23, 279
  SEED x24, 280
  SEED x25, 281
  SEED x26, 282
  SEED x27, 283
  SEED x28, 284
  SEED x29, 285
  SEED x30, 286
  sub sp, sp, #16
  mov x0, #0xa0000000
  msr nzcv, x0 // NZCV access is permitted at EL0.
  mov x0, #21
  add x0, x0, x0
  stp x0, x1, [sp]
  mov x0, xzr
  ldr x0, [sp] // Prove that the dedicated EL0 stack is accessible.
  svc #EL0_TEST_CHECK_SVC
.global el0_test_check_resume
el0_test_check_resume:
.global el0_test_privileged
el0_test_privileged:
  // This EL1 register is UNDEFINED at EL0 (EC=0), not a syscall.
  mrs x9, sctlr_el1
.global el0_test_fault_resume
el0_test_fault_resume:
  // C arms a specific sequence of fault sites. The DONE SVCs below also
  // reject a missing fault; reaching a later stage cannot count as PASS.
  svc #EL0_TEST_MEMORY_BEGIN_SVC
.global el0_test_memory_begin_resume
el0_test_memory_begin_resume:
  // An intentionally unmapped low PA, not the canary's high CPU alias.
  // Global fault/resume labels form part of C's exact-site whitelist.
  ldr x10, =__kernel_canary_phys
.global el0_test_kernel_read
el0_test_kernel_read:
  ldr x11, [x10]
.global el0_test_kernel_read_resume
el0_test_kernel_read_resume:
  SEED x10, 266
  SEED x11, 267
  svc #EL0_TEST_READ_DONE_SVC
.global el0_test_read_done_resume
el0_test_read_done_resume:
  // Attempt a write to inert data in the shared read-only code page.
  adr x10, el0_test_code_canary
.global el0_test_code_write
el0_test_code_write:
  str xzr, [x10]
.global el0_test_code_write_resume
el0_test_code_write_resume:
  SEED x10, 266
  svc #EL0_TEST_WRITE_DONE_SVC
.global el0_test_write_done_resume
el0_test_write_done_resume:
  // BR leaves LR unchanged. On an instruction abort ELR is the fetch
  // target (stack VA), not this branch's address. x12 is a safe fallback
  // destination for the instruction planted by el0_test_prepare_stack.
  ldr x10, =EL0_STACK_VA
  adr x12, el0_test_exec_resume
  br x10
.global el0_test_exec_resume
el0_test_exec_resume:
  SEED x10, 266
  SEED x12, 268
  svc #EL0_TEST_EXIT_SVC
.global el0_test_exit_resume
el0_test_exit_resume:
  brk #0 // A successful exit never returns here at EL0.
.size el0_test_entry, . - el0_test_entry

// An inert aligned write target in the executable page. If protection is
// broken, the attempted zero store cannot overwrite running instructions.
.balign 8
.global el0_test_code_canary
el0_test_code_canary:
  .quad EL0_TEST_CODE_CANARY
