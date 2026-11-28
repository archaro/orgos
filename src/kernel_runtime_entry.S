.section .text, "ax"
.balign 4
.global kernel_runtime_jump
.type kernel_runtime_jump, %function
// Preserve SP exactly. Abandon the low initialization chain; never RET.
// x0=high entry, x1=static evidence, x2=static handoff-SP output.
// DAIF is held; commit restores the original masks only after high entry.
kernel_runtime_jump:
  mov x16, x0
  mov x0, x1
  mov x3, sp
  str x3, [x2]
  mov x1, xzr
  mov x2, xzr
  mov x3, xzr
  mov x4, xzr
  mov x5, xzr
  mov x6, xzr
  mov x7, xzr
  mov x8, xzr
  mov x9, xzr
  mov x10, xzr
  mov x11, xzr
  mov x12, xzr
  mov x13, xzr
  mov x14, xzr
  mov x15, xzr
  mov x17, xzr
  mov x18, xzr
  mov x19, xzr
  mov x20, xzr
  mov x21, xzr
  mov x22, xzr
  mov x23, xzr
  mov x24, xzr
  mov x25, xzr
  mov x26, xzr
  mov x27, xzr
  mov x28, xzr
  mov x29, xzr
  mov x30, xzr
  isb
  br x16
.size kernel_runtime_jump, . - kernel_runtime_jump

.section .foreground.entry, "ax"
.balign 16
.global kernel_runtime_start
.global kernel_runtime_entry_site
.type kernel_runtime_start, %function
kernel_runtime_start:
  mov x19, x0
kernel_runtime_entry_site:
  adr x0, kernel_runtime_entry_site
  mov x1, sp
  ldr x16, runtime_complete_address
  blr x16
  mov x0, x19
  mov x29, xzr
  mov x30, xzr
  b kernel_foreground_loop
.balign 8
runtime_complete_address:
  .quad kernel_runtime_complete
.size kernel_runtime_start, . - kernel_runtime_start

.section .foreground.services, "a"
.balign 8
.global kernel_runtime_services
.type kernel_runtime_services, %object
kernel_runtime_services:
  .quad runtime_usb, runtime_midi, runtime_poll, runtime_delay
.size kernel_runtime_services, . - kernel_runtime_services

.section .rodata.runtime_manifest, "a"
.balign 8
.global kernel_runtime_manifest
.type kernel_runtime_manifest, %object
kernel_runtime_manifest:
  .quad __runtime_start, __runtime_end, kernel_runtime_start
  .quad kernel_runtime_entry_site, kernel_runtime_services
  .quad __runtime_lma, __runtime_services_lma
  // Reviewed compiler return instructions; build audit requires exact BLR+4.
  .quad runtime_after_usb, runtime_after_midi - 4, runtime_after_poll - 8
  .quad runtime_after_delay
  .quad runtime_after_usb, runtime_after_midi, runtime_after_poll
  .quad runtime_after_delay
  .quad runtime_usb, runtime_midi, runtime_poll, runtime_delay
  .quad runtime_usb_site, runtime_midi_site, runtime_poll_site
  .quad runtime_delay_site
.size kernel_runtime_manifest, . - kernel_runtime_manifest
