#include "kernel_image_layout.h"
#include "fdt_boot.h"

// Core-0-only physical bootstrap. No ordinary C symbol is called low.
// link.ld puts this section at VA = PA = 0x80000; .text.entry is high.
//
// Assembly notation used here:
// - x0..x30 are 64-bit registers; wN names the low 32 bits (writes zero
//   the upper half). xzr reads as zero and discards writes.
// - SP grows down and must stay 16-byte aligned. x29 is the conventional
//   frame pointer, x30 the link register (BL's return address).
// - MRS reads a system register; MSR writes one. LDR =symbol loads an
//   address/constant from a literal pool; LDR [register] reads memory.
// - Numeric labels can repeat: 1b means nearest preceding 1:, 2f the next
//   2:. B.LO/B.HS compare unsigned values; SUBS also updates NZCV flags.
// Directives describe the ELF object rather than execute on the CPU:
// .section selects code/data storage, .global exports a linker symbol,
// .type/.size describe a function for tools, .balign pads to a byte
// alignment, and .ltorg emits constants used by LDR =... pseudo-ops.
// Until the final branch, x19 holds the firmware's incoming FDT PA.
// Other registers are bootstrap scratch; there is no C caller to preserve.
.section .text.boot, "ax"
.global _start
.type _start, %function
_start:
  // Preserve the firmware argument before checking core/exception level.
  mov x19, x0
  mrs x0, mpidr_el1
  and x0, x0, #0xff
  cbnz x0, boot_halt
  // CurrentEL encodes EL as EL << 2: 8 is EL2, 4 is EL1.
  mrs x0, CurrentEL
  cmp x0, #8
  b.eq boot_el2
  cmp x0, #4
  b.eq boot_el1
boot_halt:
  wfe
  b boot_halt
boot_el2:
  // HCR.RW (bit 31) selects AArch64 for EL1. Permit the EL1 physical
  // counter/timer, use no virtual counter offset, and remove EL2 FP traps.
  mov x0, #0x80000000
  msr hcr_el2, x0
  mov x0, #3
  msr cnthctl_el2, x0
  msr cntvoff_el2, xzr
  // Cortex-A72 CPTR_EL2 RES1[13:12,9:0]; EL1 owns FP trapping.
  mov x0, #0x33ff
  msr cptr_el2, x0
  // No EL2 PMU/debug traps or Hyp counters; HPMN must be 1..PMCR.N.
  mrs x0, pmcr_el0
  ubfx x0, x0, #11, #5
  msr mdcr_el2, x0
  // Cortex-A72 SCTLR baseline: required RES1 bits set; MMU (M), data
  // cache (C) and instruction cache (I) still off.
  ldr x0, =0x30d00800
  msr sctlr_el1, x0
  // SPSR = DAIF masks 0x3c0 | EL1h mode 5 (EL1 using SP_EL1).
  // ERET takes its destination from ELR_EL2 and status from SPSR_EL2;
  // unlike RET, it changes exception level and does not use x30.
  mov x0, #0x3c5
  msr spsr_el2, x0
  adr x0, boot_el1
  msr elr_el2, x0
  isb
  eret
boot_el1:
  // Mask Debug, SError, IRQ and FIQ; select the dedicated EL1 stack.
  // Reject entry with inherited translation/caches: these tables assume
  // a physical start, not an unknown firmware translation regime.
  msr daifset, #0xf
  msr spsel, #1
  mrs x0, sctlr_el1
  tbnz x0, #0, boot_halt
  tbnz x0, #2, boot_halt
  tbnz x0, #12, boot_halt
  // Common EL1 policy, before pinning SCTLR/MMU state. RMW preserves
  // unrelated fields and required reserved bits. EL0 cannot alter DAIF,
  // use cache maintenance/CTR/DC ZVA, or execute WFI/WFE directly.
  // E0E/EE=0 select little endian; A/SA0=0 retain the existing normal-memory
  // unaligned-access policy rather than inheriting a different EL0 contract.
  ldr x1, =((1 << 26) | (1 << 25) | (1 << 24) | (1 << 18) | (1 << 16) | (1 << 15) | (1 << 14) | (1 << 9) | (1 << 4) | (1 << 1))
  bic x0, x0, x1
  msr sctlr_el1, x0
  // Cortex-A72 CPACR FPEN=00 traps FP/SIMD and FPCR/FPSR at EL0/EL1.
  // No FP owner exists; -mgeneral-regs-only remains a kernel requirement.
  msr cpacr_el1, xzr
  msr cntkctl_el1, xzr // No EL0 counter/timer access or event stream.
  msr pmuserenr_el0, xzr // No EL0 PMU access, including cycle counter.
  // Unlock the OS debug lock before setting the monitor policy. Preserve
  // unknown/reserved debug fields; disable monitor/step and trap EL0 DCC.
  msr oslar_el1, xzr
  isb
  mrs x0, mdscr_el1
  ldr x1, =((1 << 15) | (1 << 13) | 1)
  bic x0, x0, x1
  orr x0, x0, #(1 << 12)
  msr mdscr_el1, x0
  msr tpidr_el0, xzr // Defined kernel value; applications own opaque copies.
  msr tpidrro_el0, xzr // Fixed read-only zero; no TLS ABI.
  isb
  // Require the original 4 KiB granule encoding and at least 36 PA bits.
  // TGran4 is bits 31:28; PARange is bits 3:0 (0 = 32 bits, >6 reserved).
  mrs x0, id_aa64mmfr0_el1
  ubfx x1, x0, #28, #4
  cbnz x1, boot_halt
  and x0, x0, #15
  cbz x0, boot_halt
  cmp x0, #6
  b.hi boot_halt
  // Inspect only the fixed header under the existing trusted low-RAM
  // firmware contract. No BSS, tables, stack frame or high C is used.
  cbz x19, boot_halt
  tst x19, #7
  b.ne boot_halt
  ldr x0, =(FDT_BOOT_LIMIT - FDT_HEADER_SIZE)
  cmp x19, x0
  b.hi boot_halt
  ldr w0, [x19]
  rev w0, w0
  ldr w1, =FDT_MAGIC
  cmp w0, w1
  b.ne boot_halt
  ldr w1, [x19, #4]
  rev w1, w1
  cmp w1, #FDT_HEADER_SIZE
  b.lo boot_halt
  ldr x0, =FDT_MAX_SIZE
  cmp x1, x0
  b.hi boot_halt
  ldr x0, =FDT_BOOT_LIMIT
  sub x0, x0, x19
  cmp x1, x0
  b.hi boot_halt
  add x1, x19, x1 // Bounded above: cannot overflow.
  ldr x0, =__image_phys_end
  cmp x19, x0
  b.hs boot_fdt_checked
  ldr x0, =__image_phys_start
  cmp x1, x0
  b.hi boot_halt
boot_fdt_checked:
  ldr x0, =__stack_top_phys
  mov sp, x0
  // Clear physical kernel BSS before adopting high pointers.
  ldr x0, =__bss_phys_start
  ldr x1, =__bss_phys_end
1: cmp x0, x1
  b.hs 2f
  str xzr, [x0], #8
  b 1b
// Store the FDT PA only after zeroing BSS, where its global lives.
2: ldr x0, =__fdt_pointer_phys
  str x19, [x0]
  // NOLOAD tables are reserved by the linker, not zeroed by firmware.
  ldr x0, =boot_tables_start
  ldr x1, =boot_tables_end
3: cmp x0, x1
  b.hs 4f
  str xzr, [x0], #8
  b 3b
4:
  // Upper: 8 RAM L2s, PCIe L2 and the active protected L3 prefix.
  // Each 4 KiB table holds 512 eight-byte descriptors. L1 entries span
  // 1 GiB, L2 blocks 2 MiB, L3 pages 4 KiB. A next-table PA is ORed with
  // type 3; a block uses type 1, a final page type 3.
  // x0 = descriptor cursor/root, x1 = PA, x2 = index/count, x3 = entry;
  // x4 supplies leaf attributes in the loops below.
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
  // PCIe PA 0x600000000 is L1 entry 24: byte offset 24 * 8.
  str x1, [x0, #192]
  ldr x0, =boot_ram_l2
  mov x1, #0
  // Leaf fields: PXN bit 53, UXN bit 54, AF bit 10, SH bits 9:8,
  // AP bits 7:6, AttrIdx bits 4:2. AP=0 allows only EL1 read/write;
  // SH=3 is inner-shareable, AttrIdx=2 selects MAIR's normal WB memory.
  // PXN/UXN deny instruction fetch at EL1/EL0 respectively.
  ldr x4, =0x0060000000000709 // WB, AF, inner, PXN/UXN, block
  mov x2, #4096
6: orr x3, x1, x4
  str x3, [x0], #8
  add x1, x1, #0x200000
  subs x2, x2, #1
  b.ne 6b
  // The preceding 4096 blocks cover 8 GiB. Replace the peripheral hole
  // [0xfc000000, 4 GiB) with 32 Device-nGnRnE/XN blocks: AttrIdx=0,
  // AF=1, no normal-memory cache/shareability attributes.
  ldr x0, =boot_ram_l2 + 3*4096 + 480*8
  ldr x1, =0xfc000000
  ldr x4, =0x0060000000000401
  mov x2, #32
7: orr x3, x1, x4
  str x3, [x0], #8
  add x1, x1, #0x200000
  subs x2, x2, #1
  b.ne 7b
  // Same Device attributes for the 64 MiB PCIe window.
  ldr x0, =boot_pcie_l2
  ldr x1, =0x600000000
  mov x2, #32
8: orr x3, x1, x4
  str x3, [x0], #8
  add x1, x1, #0x200000
  subs x2, x2, #1
  b.ne 8b
  // Attach exactly the required protected L3s. The reserved tail stays
  // zero and unlinked. All writes precede translation activation.
  ldr x0, =boot_ram_l2
  ldr x1, =boot_protected_l3
  ldr x2, =__image_protected_blocks
14:
  orr x3, x1, #3
  str x3, [x0], #8
  add x1, x1, #4096
  subs x2, x2, #1
  b.ne 14b
  ldr x0, =boot_protected_l3
  mov x1, #0
  ldr x9, =__image_protected_end
  ldr x5, =__text_start - 0xffffff8000000000
  ldr x6, =__text_end - 0xffffff8000000000
  ldr x7, =__rodata_start - 0xffffff8000000000
  ldr x8, =__rodata_end - 0xffffff8000000000
// Default is EL1 RW/XN. AP=2 makes a page EL1 read-only. Text clears
// PXN only; rodata and the upper alias of the low bootstrap remain XN.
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
  cmp x1, x9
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
  // L3 index 128 (offset 1024) maps PA 0x80000, privileged RO/execute.
  // This is the only low address needed while enabling translation.
  ldr x0, =boot_lower_l3
  ldr x1, =0x004000000008078b
  str x1, [x0, #1024]
  // TTBR0 serves low VAs; TTBR1 serves KERNEL_BASE + physical addresses.
  ldr x0, =boot_lower
  msr ttbr0_el1, x0
  ldr x0, =boot_upper
  msr ttbr1_el1, x0
  // MAIR bytes: index 0 = Device-nGnRnE (0x00), 1 = Normal non-cacheable
  // (0x44), 2 = Normal write-back/read+write allocate (0xff).
  ldr x0, =0xff4400
  msr mair_el1, x0
  // TCR: T0SZ=28 (36-bit low VA), T1SZ=25 (39-bit high VA), IPS=1
  // (36-bit PA). Both walks enabled, 4 KiB granules, inner-shareable
  // write-back/write-allocate table walks. These sizes start at L1.
  ldr x0, =0x00000001b519351c
  msr tcr_el1, x0
  // DSB completes table writes; ISB makes control-register changes visible
  // to subsequent instructions. Discard old translations and wait for
  // invalidation before using the new regime (single active boot core).
  dsb sy
  isb
  tlbi vmalle1
  dsb sy
  isb
  // Discard stale instructions before enabling instruction caching.
  ic iallu
  dsb sy
  isb
  mrs x0, sctlr_el1
  // Set M(0), C(2), I(12), WXN(19): writable pages cannot execute.
  ldr x1, =0x81005
  orr x0, x0, x1
  msr sctlr_el1, x0
  isb
  // Translation is now active, but PC is still on the low bootstrap
  // page. Adopt high SP/VBAR before branching to high code. x2 carries
  // the physical empty TTBR0 root across that branch.
  ldr x0, =__stack_top
  mov sp, x0
  ldr x0, =exception_vectors
  msr vbar_el1, x0
  ldr x2, =__idle_root_phys
  ldr x16, =kernel_entry
  // There is no caller: clear frame/link chains and branch without link.
  mov x29, xzr
  mov x30, xzr
  isb
  br x16
// Emit LDR =... literal constants inside the executable bootstrap page.
.ltorg
.size _start, . - _start

.section .text.entry, "ax"
.global kernel_entry
.type kernel_entry, %function
kernel_entry:
  // Already high PC/SP/VBAR. Retire the last bootstrap identity mapping.
  // x2 is a zeroed root in kernel BSS; it deliberately maps no low VAs.
  // Flush translations after switching roots, then tail-branch to C.
  // main must not return: there is no bootstrap C call frame beneath it.
  dsb sy
  msr ttbr0_el1, x2
  isb
  tlbi vmalle1
  dsb sy
  isb
  b main
.size kernel_entry, . - kernel_entry

// Bounded NOLOAD capacity for TTBR1; three temporary TTBR0 pages.
// Only the linked-image-derived protected prefix is attached.
// .skip reserves bytes; the explicit zero loop above initializes them.
.section .boot.tables, "aw", %nobits
.balign 4096
.global boot_tables_start, boot_tables_end
boot_tables_start:
.global boot_upper
boot_upper: .skip 4096
.global boot_ram_l2, boot_protected_l3
boot_ram_l2: .skip 8*4096
boot_pcie_l2: .skip 4096
boot_protected_l3: .skip KERNEL_IMAGE_L3_CAPACITY * 4096
boot_lower: .skip 4096
boot_lower_l2: .skip 4096
boot_lower_l3: .skip 4096
boot_tables_end:
