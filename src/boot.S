// Core-0-only physical bootstrap. No ordinary C symbol is called low.
.section .text.boot, "ax"
.global _start
.type _start, %function
_start:
  mov x19, x0
  mrs x0, mpidr_el1
  and x0, x0, #0xff
  cbnz x0, boot_halt
  mrs x0, CurrentEL
  cmp x0, #8
  b.eq boot_el2
  cmp x0, #4
  b.eq boot_el1
boot_halt:
  wfe
  b boot_halt
boot_el2:
  mov x0, #0x80000000
  msr hcr_el2, x0
  mov x0, #3
  msr cnthctl_el2, x0
  msr cntvoff_el2, xzr
  msr cptr_el2, xzr
  ldr x0, =0x30d00800
  msr sctlr_el1, x0
  mov x0, #0x3c5
  msr spsr_el2, x0
  adr x0, boot_el1
  msr elr_el2, x0
  isb
  eret
boot_el1:
  msr daifset, #0xf
  msr spsel, #1
  mrs x0, sctlr_el1
  tbnz x0, #0, boot_halt
  tbnz x0, #2, boot_halt
  tbnz x0, #12, boot_halt
  mrs x0, id_aa64mmfr0_el1
  ubfx x1, x0, #28, #4
  cbnz x1, boot_halt
  and x0, x0, #15
  cbz x0, boot_halt
  cmp x0, #6
  b.hi boot_halt
  ldr x0, =__stack_top_phys
  mov sp, x0
  // Clear physical kernel BSS before adopting high pointers.
  ldr x0, =__bss_phys_start
  ldr x1, =__bss_phys_end
1: cmp x0, x1
  b.hs 2f
  str xzr, [x0], #8
  b 1b
2: ldr x0, =__fdt_pointer_phys
  str x19, [x0]
  ldr x0, =boot_tables_start
  ldr x1, =boot_tables_end
3: cmp x0, x1
  b.hs 4f
  str xzr, [x0], #8
  b 3b
4:
  // Upper: 8 RAM L2s, PCIe L2 and a protected first-2-MiB L3.
  ldr x0, =boot_upper
  ldr x1, =boot_ram_l2
  mov x2, #0
5: orr x3, x1, #3
  str x3, [x0, x2, lsl #3]
  add x1, x1, #4096
  add x2, x2, #1
  cmp x2, #8
  b.lo 5b
  ldr x1, =boot_pcie_l2
  orr x1, x1, #3
  str x1, [x0, #192]
  ldr x0, =boot_ram_l2
  mov x1, #0
  ldr x4, =0x0060000000000709 // WB, AF, inner, PXN/UXN, block
  mov x2, #4096
6: orr x3, x1, x4
  str x3, [x0], #8
  add x1, x1, #0x200000
  subs x2, x2, #1
  b.ne 6b
  // Overwrite the peripheral hole with Device-nGnRnE/XN blocks.
  ldr x0, =boot_ram_l2 + 3*4096 + 480*8
  ldr x1, =0xfc000000
  ldr x4, =0x0060000000000401
  mov x2, #32
7: orr x3, x1, x4
  str x3, [x0], #8
  add x1, x1, #0x200000
  subs x2, x2, #1
  b.ne 7b
  ldr x0, =boot_pcie_l2
  ldr x1, =0x600000000
  mov x2, #32
8: orr x3, x1, x4
  str x3, [x0], #8
  add x1, x1, #0x200000
  subs x2, x2, #1
  b.ne 8b
  ldr x0, =boot_ram_l2
  ldr x1, =boot_first_l3
  orr x1, x1, #3
  str x1, [x0]
  ldr x0, =boot_first_l3
  mov x1, #0
  ldr x5, =__text_start - 0xffffff8000000000
  ldr x6, =__text_end - 0xffffff8000000000
  ldr x7, =__rodata_start - 0xffffff8000000000
  ldr x8, =__rodata_end - 0xffffff8000000000
9: ldr x4, =0x006000000000070b // RW/XN normal page
  cmp x1, #0x80000
  b.ne 13f
  ldr x4, =0x006000000000078b
  b 12f
13: cmp x1, x5
  b.lo 10f
  cmp x1, x6
  b.hs 10f
  ldr x4, =0x004000000000078b // Privileged RO executable, UXN
  b 12f
10: cmp x1, x7
  b.lo 11f
  cmp x1, x8
  b.hs 11f
  ldr x4, =0x006000000000078b // Privileged RO/XN
11:
12: orr x3, x1, x4
  str x3, [x0], #8
  add x1, x1, #4096
  cmp x1, #0x200000
  b.lo 9b
  // Lower bootstrap hierarchy maps only the one executable bootstrap page.
  ldr x0, =boot_lower
  ldr x1, =boot_lower_l2
  orr x1, x1, #3
  str x1, [x0]
  ldr x0, =boot_lower_l2
  ldr x1, =boot_lower_l3
  orr x1, x1, #3
  str x1, [x0]
  ldr x0, =boot_lower_l3
  ldr x1, =0x004000000008078b
  str x1, [x0, #1024]
  ldr x0, =boot_lower
  msr ttbr0_el1, x0
  ldr x0, =boot_upper
  msr ttbr1_el1, x0
  ldr x0, =0xff4400
  msr mair_el1, x0
  ldr x0, =0x00000001b519351c
  msr tcr_el1, x0
  dsb sy
  isb
  tlbi vmalle1
  dsb sy
  isb
  ic iallu
  dsb sy
  isb
  mrs x0, sctlr_el1
  ldr x1, =0x81005
  orr x0, x0, x1
  msr sctlr_el1, x0
  isb
  ldr x0, =__stack_top
  mov sp, x0
  ldr x0, =exception_vectors
  msr vbar_el1, x0
  ldr x2, =__idle_root_phys
  ldr x16, =kernel_entry
  mov x29, xzr
  mov x30, xzr
  isb
  br x16
.ltorg
.size _start, . - _start

.section .text.entry, "ax"
.global kernel_entry
.type kernel_entry, %function
kernel_entry:
  // Already high PC/SP/VBAR. Retire the last bootstrap identity mapping.
  dsb sy
  msr ttbr0_el1, x2
  isb
  tlbi vmalle1
  dsb sy
  isb
  b main
.size kernel_entry, . - kernel_entry

.section .boot.tables, "aw", %nobits
.balign 4096
boot_tables_start:
.global boot_upper
boot_upper: .skip 4096
boot_ram_l2: .skip 8*4096
boot_pcie_l2: .skip 4096
boot_first_l3: .skip 4096
boot_lower: .skip 4096
boot_lower_l2: .skip 4096
boot_lower_l3: .skip 4096
boot_tables_end:
