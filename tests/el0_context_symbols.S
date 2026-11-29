// Synthetic link-time addresses for the native context fixture. Keep these
// in a separate object so native PC-relative relocations are resolved by
// the linker, as they are for the real kernel's linker-defined symbols.
// No AArch64 instructions are assembled here: this file builds with the
// native host assembler. .set defines a numeric symbol, allocating no RAM.
// Stack numbers are fixture backing addresses, not production high VAs.
.global __el0_stack_bottom
.set __el0_stack_bottom, 0x1b4000
.global __el0_stack_top
.set __el0_stack_top, 0x1b5000
.global __el0_stack1_bottom
.set __el0_stack1_bottom, 0x1b5000
.global __el0_stack1_top
.set __el0_stack1_top, 0x1b6000
// Entry/fault/resume sites satisfy exact-PC checks in production C.
.global el0_context_program
.set el0_context_program, 0x100000
.global el0_context_fault_program
.set el0_context_fault_program, 0x100010
.global el0_context_stack_fault_program
.set el0_context_stack_fault_program, 0x100020
.global el0_context_stack_read
.set el0_context_stack_read, 0x100098
.global el0_context_fault_read
.set el0_context_fault_read, 0x100090
.global el0_context_program_resume
.set el0_context_program_resume, 0x100080
.global el0_context_exit_resume
.set el0_context_exit_resume, 0x100100
// Exclusive end of the synthetic instruction range.
.global el0_context_program_end
.set el0_context_program_end, 0x100104
// Tell the host linker this object needs no executable host stack. This
// metadata is unrelated to the kernel MMU's execute-never stack policy.
.section .note.GNU-stack,"",%progbits

// Synthetic EL1 SVC return site for the native exception dispatcher.
.global exception_test_resume
.set exception_test_resume, 0x84000
