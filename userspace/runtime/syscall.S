// SPDX-License-Identifier: MIT
#include "syscall_abi.h"

.text
.balign 4
.global orgos_syscall_raw
.type orgos_syscall_raw, %function
orgos_syscall_raw:
  mov x8, x0
  mov x0, x1
  mov x1, x2
  mov x2, x3
  mov x3, x4
  mov x4, x5
  mov x5, x6
  svc #SYSCALL_SVC
// Private instruction-site observation for the acceptance diagnostic only.
.global orgos_syscall_resume
.type orgos_syscall_resume, %function
orgos_syscall_resume:
  ret
.size orgos_syscall_resume, . - orgos_syscall_resume
.size orgos_syscall_raw, . - orgos_syscall_raw
.section .note.GNU-stack, "", %progbits
