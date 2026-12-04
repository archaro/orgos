// Zero-byte input establishes file-backed immutable padding with GNU ld.
// It contributes no logical constant and no payload bytes of its own.
.section .rodata.backing,"a",%progbits
.section .note.GNU-stack,"",%progbits
