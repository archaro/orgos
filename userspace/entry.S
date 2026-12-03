#include "syscall_abi.h"
#include "acceptance.h"

.section .text.entry, "ax"
.global acceptance_entry
.type acceptance_entry, %function
acceptance_entry:
  bl acceptance_run
  // The later verifier reads the globals after this bounded suspension.
  // This is not EXIT or a runtime: it must reset rather than resume us.
  mov x0, #0
  mov x1, #0
  mov x2, #0
  mov x3, #0
  mov x4, #0
  mov x5, #0
  mov x8, #SYSCALL_NOP
  svc #SYSCALL_SVC
  brk #0
.size acceptance_entry, . - acceptance_entry

.section .note.GNU-stack, "", %progbits

// Acceptance-only AAPCS64 bridge: seven integer arguments arrive in x0..x6.
// No callee-saved register is touched; the ABI returns the two-word struct
// in x0/x1. The external call tells C that memory and caller-saved state
// may change. No reusable userspace wrapper ABI is introduced.
.section .text.entry, "ax"
.global acceptance_call
.type acceptance_call, %function
acceptance_call:
  mov x8, x0
  mov x0, x1
  mov x1, x2
  mov x2, x3
  mov x3, x4
  mov x4, x5
  mov x5, x6
  svc #SYSCALL_SVC
.global acceptance_call_resume
.type acceptance_call_resume, %function
acceptance_call_resume:
  ret
.size acceptance_call_resume, . - acceptance_call_resume
.size acceptance_call, . - acceptance_call

.global acceptance_finish
.type acceptance_finish, %function
acceptance_finish:
  mov x0, #0
  mov x1, #0
  mov x2, #0
  mov x3, #0
  mov x4, #0
  mov x5, #0
  mov x8, #SYSCALL_NOP
  svc #SYSCALL_SVC
.global acceptance_complete
.type acceptance_complete, %function
acceptance_complete:
  brk #0
.size acceptance_complete, . - acceptance_complete
.size acceptance_finish, . - acceptance_finish

// Explicit hardware negatives: target supplied only by the trusted test.
.global acceptance_fault
.type acceptance_fault, %function
acceptance_fault:
  cmp x0, #ACCEPTANCE_STORE_CONSTANT
  b.ls .Lstore
  cmp x0, #ACCEPTANCE_GUARD
  b.eq .Lload
  cmp x0, #ACCEPTANCE_PEER_ALIAS
  b.eq .Lload
.global acceptance_branch
.type acceptance_branch, %function
acceptance_branch:
  br x1
.size acceptance_branch, . - acceptance_branch
.global acceptance_store
.type acceptance_store, %function
acceptance_store:
.Lstore:
  str xzr, [x1]
.size acceptance_store, . - acceptance_store
  brk #0
.global acceptance_load
.type acceptance_load, %function
acceptance_load:
.Lload:
  ldr x0, [x1]
.size acceptance_load, . - acceptance_load
  brk #0
.size acceptance_fault, . - acceptance_fault
