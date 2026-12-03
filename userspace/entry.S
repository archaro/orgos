#include "syscall_abi.h"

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
