// SPDX-License-Identifier: MIT
.section .text.entry, "ax"
.balign 4
.global _start
.type _start, %function
_start:
  bl main
  bl orgos_exit
  brk #0
.size _start, . - _start
.section .note.GNU-stack, "", %progbits
