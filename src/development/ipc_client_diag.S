#include "ipc_client_diag.h"
#include "el0_layout.h"
#include "el0_context_diag.h"
#include "syscall_abi.h"
#include "ipc_abi.h"

// No extra stack allocations or calls. SP is the private page base.
.macro CLIENT_SNAPSHOT offset
  stp x0, x1, [sp, #(\offset + 0)]
  stp x2, x3, [sp, #(\offset + 16)]
  stp x4, x5, [sp, #(\offset + 32)]
  stp x6, x7, [sp, #(\offset + 48)]
  stp x8, x9, [sp, #(\offset + 64)]
  stp x10, x11, [sp, #(\offset + 80)]
  stp x12, x13, [sp, #(\offset + 96)]
  stp x14, x15, [sp, #(\offset + 112)]
  stp x16, x17, [sp, #(\offset + 128)]
  stp x18, x19, [sp, #(\offset + 144)]
  stp x20, x21, [sp, #(\offset + 160)]
  stp x22, x23, [sp, #(\offset + 176)]
  stp x24, x25, [sp, #(\offset + 192)]
  stp x26, x27, [sp, #(\offset + 208)]
  stp x28, x29, [sp, #(\offset + 224)]
  str x30, [sp, #(\offset + 240)]
  mrs x0, nzcv
  str x0, [sp, #(\offset + IPC_CLIENT_NZCV)]
  mov x0, sp
  str x0, [sp, #(\offset + IPC_CLIENT_SP)]
.endm

.section ".el0.text", "ax"
.balign 4
.global ipc_client_program
.type ipc_client_program, %function
ipc_client_program:
  sub sp, sp, #1, lsl #12
.Lcase:
  ldr x0, [sp, #IPC_CLIENT_INDEX]
  cmp x0, #IPC_CLIENT_CASES
  b.eq .Ldone
  b.hi .Lvector_fail
  ldr x1, [sp, #IPC_CLIENT_FAULT_AFTER]
  cbz x1, .Lseed
  cmp x0, x1
  b.eq ipc_client_fault
.Lseed:
  // Every request is generated here. Case 1 consumes a byte of the prior
  // verified reply, transforms it, and uses it to generate the next one.
  cmp x0, #IPC_CLIENT_DERIVED_CASE
  b.ne .Lordinary_seed
  ldrb w2, [sp, #(IPC_CLIENT_ARENA + IPC_CLIENT_REPLY_OFFSET)]
  mov x1, #0x5a
  eor x2, x2, x1
  b .Lfill
.Lordinary_seed:
  ldr x2, [sp, #IPC_CLIENT_BASE_SEED]
  mov x1, #7
  madd x2, x0, x1, x2
.Lfill:
  str x2, [sp, #IPC_CLIENT_SEED]
  add x3, sp, #IPC_CLIENT_ARENA
  add x4, sp, #IPC_CLIENT_EXPECTED
  mov x5, #0
1:
  add x6, x2, x5, lsl #4
  add x6, x6, x5
  tst x5, #7
  csel x6, xzr, x6, eq
  strb w6, [x3, x5]
  strb w6, [x4, x5]
  add x5, x5, #1
  cmp x5, #IPC_CLIENT_ARENA_BYTES
  b.lo 1b
  // Expected reply uses the original arena, so all overlap directions are
  // checked against the complete request, not against partially copied data.
  lsl x0, x0, #6
  add x0, sp, x0
  add x0, x0, #IPC_CLIENT_TABLE
  ldr x1, [x0, #48]
  cbnz x1, .Linvoke
  ldr x5, [x0, #56]
  cmp x5, #IPC_MAX_REPLY
  b.hi .Lvector_fail
  cbz x5, .Linvoke
  ldr x6, [x0, #16]
  ldr x7, [x0, #32]
  sub x6, x6, x3
  sub x7, x7, x3
  mov x8, #IPC_CLIENT_ARENA_BYTES
  sub x8, x8, x5
  cmp x6, x8
  b.hi .Lvector_fail
  cmp x7, x8
  b.hi .Lvector_fail
  add x7, x4, x7
  mov x8, #0
2:
  add x9, x6, x8
  ldrb w9, [x3, x9]
  strb w9, [x7, x8]
  add x8, x8, #1
  cmp x8, x5
  b.lo 2b
.Linvoke:
  add x0, sp, #IPC_CLIENT_TEMPLATE
  ldp x6, x7, [x0, #48]
  ldp x8, x9, [x0, #64]
  ldp x10, x11, [x0, #80]
  ldp x12, x13, [x0, #96]
  ldp x14, x15, [x0, #112]
  ldp x16, x17, [x0, #128]
  ldp x18, x19, [x0, #144]
  ldp x20, x21, [x0, #160]
  ldp x22, x23, [x0, #176]
  ldp x24, x25, [x0, #192]
  ldp x26, x27, [x0, #208]
  ldp x28, x29, [x0, #224]
  ldr x30, [x0, #240]
  ldr x0, [sp, #IPC_CLIENT_INDEX]
  lsl x0, x0, #6
  add x0, sp, x0
  add x0, x0, #IPC_CLIENT_TABLE
  ldp x2, x3, [x0, #16]
  ldp x4, x5, [x0, #32]
  ldr x1, [x0, #8]
  ldr x0, [x0]
  mov x8, #0xa0000000
  msr nzcv, x8
  mov x8, #SYSCALL_IPC_CALL
  CLIENT_SNAPSHOT IPC_CLIENT_BEFORE
  ldr x0, [sp, #IPC_CLIENT_BEFORE]
  svc #SYSCALL_SVC
.global ipc_client_resume
ipc_client_resume:
  CLIENT_SNAPSHOT IPC_CLIENT_AFTER
  ldr x0, [sp, #IPC_CLIENT_CONTINUATIONS]
  add x0, x0, #1
  str x0, [sp, #IPC_CLIENT_CONTINUATIONS]
  add x4, sp, #IPC_CLIENT_BEFORE
  mov x5, sp
  mov x6, #2
3:
  ldr x0, [x4, x6, lsl #3]
  ldr x1, [x5, x6, lsl #3]
  cmp x0, x1
  b.ne .Lreg_fail
  add x6, x6, #1
  cmp x6, #31
  b.lo 3b
  ldr x0, [x4, #IPC_CLIENT_SP]
  ldr x1, [x5, #IPC_CLIENT_SP]
  cmp x0, x1
  b.ne .Lsp_fail
  ldr x0, [x4, #IPC_CLIENT_NZCV]
  ldr x1, [x5, #IPC_CLIENT_NZCV]
  cmp x0, x1
  b.ne .Lnzcv_fail
  ldr x2, [sp, #IPC_CLIENT_INDEX]
  lsl x3, x2, #6
  add x3, sp, x3
  add x3, x3, #IPC_CLIENT_TABLE
  ldp x0, x1, [sp]
  str x0, [sp, #IPC_CLIENT_STATUS]
  str x1, [sp, #IPC_CLIENT_LENGTH]
  ldr x4, [x3, #48]
  cmp x0, x4
  b.ne .Lstatus_fail
  ldr x4, [x3, #56]
  cmp x1, x4
  b.ne .Llength_fail
  add x3, sp, #IPC_CLIENT_ARENA
  add x4, sp, #IPC_CLIENT_EXPECTED
  mov x6, #0
4:
  ldrb w0, [x3, x6]
  ldrb w1, [x4, x6]
  cmp w0, w1
  b.ne .Lbytes_fail
  add x6, x6, #1
  cmp x6, #IPC_CLIENT_ARENA_BYTES
  b.lo 4b
  ldr x0, [sp, #IPC_CLIENT_VERIFIED]
  mov x1, #1
  lsl x1, x1, x2
  orr x0, x0, x1
  str x0, [sp, #IPC_CLIENT_VERIFIED]
  add x2, x2, #1
  str x2, [sp, #IPC_CLIENT_INDEX]
  str x2, [sp, #IPC_CLIENT_COMPLETED]
  b .Lcase
.Ldone:
  mov x0, #IPC_CLIENT_DONE_VALUE
  str x0, [sp, #IPC_CLIENT_DONE]
  mov x0, #42
  b .Lexit
.Lreg_fail:
  mov x0, #IPC_CLIENT_FAIL_REG
  b .Lfail
.Lsp_fail:
  mov x0, #IPC_CLIENT_FAIL_SP
  b .Lfail
.Lnzcv_fail:
  mov x0, #IPC_CLIENT_FAIL_NZCV
  b .Lfail
.Lstatus_fail:
  mov x0, #IPC_CLIENT_FAIL_STATUS
  b .Lfail
.Llength_fail:
  mov x0, #IPC_CLIENT_FAIL_LENGTH
  b .Lfail
.Lbytes_fail:
  mov x0, #IPC_CLIENT_FAIL_BYTES
  b .Lfail
.Lvector_fail:
  mov x0, #IPC_CLIENT_FAIL_VECTOR
.Lfail:
  str x0, [sp, #IPC_CLIENT_FAILURE]
  str x6, [sp, #IPC_CLIENT_DETAIL]
  mov x0, #1
.Lexit:
  svc #EL0_CONTEXT_EXIT_SVC
.global ipc_client_exit_resume
ipc_client_exit_resume:
  brk #0
.global ipc_client_fault
ipc_client_fault:
  brk #0
.global ipc_client_program_end
ipc_client_program_end:
.size ipc_client_program, . - ipc_client_program
