#include "process_limits.h"
#include "kernel_image_layout.h"
#include "el0_layout.h"
/*
 * Fixed-address image for the Raspberry Pi firmware, loaded at PA 0x80000.
 *
 * VMA (virtual memory address): where instructions/data are used at runtime.
 * LMA (load memory address): where their backing bytes live in physical RAM.
 * Ordinary kernel VMAs are KERNEL_BASE + LMA. The bootstrap and user program
 * deliberately keep low VMAs; they have different lifetimes/permissions.
 *
 * In SECTIONS, '.' is the VMA location counter. AT(...) supplies the LMA;
 * ADDR/SIZEOF refer to an output section's VMA/size, LOADADDR to its LMA.
 * ALIGN(4096) keeps protection boundaries on the MMU's 4 KiB pages. Symbols
 * assigned with '=' name addresses/numbers; these assignments store no data.
 *
 * The firmware loads kernel8.img, not this ELF's headers. GNU objcopy uses
 * LMAs to put bytes at LMA - 0x80000 in that file, so high VMAs do not create
 * an enormous gap. The ELF is retained for symbols, disassembly and debugging.
 */
ENTRY(_start)
/* Explicit ELF load segments keep code and writable data separate.
 * FLAGS is PF_R=4, PF_W=2, PF_X=1: 5=RX, 6=RW, 4=R; none is writable+X.
 * Headers are ordered by VMA: low user code precedes high kernel text here,
 * even though that kernel text is stored before it in physical RAM.
 * Page-table AP/PXN/UXN bits impose runtime permissions beyond ELF flags.
 */
PHDRS {
  bootstrap PT_LOAD FLAGS(5);
  bootdata PT_LOAD FLAGS(6);
  user PT_LOAD FLAGS(5);
  text PT_LOAD FLAGS(5);
  rodata PT_LOAD FLAGS(4);
  data PT_LOAD FLAGS(6);
}
/* Start of the 39-bit upper region selected by TCR_EL1/TTBR1_EL1. */
KERNEL_BASE = 0xffffff8000000000;
SECTIONS {
  /* Only assembly needed before translation is linked at the firmware PA.
   * KEEP retains the entry even if section garbage collection is enabled.
   * The linker pads this entire output section to exactly one page.
   */
  . = 0x80000;
  __image_phys_start = .;
  .bootstrap : AT(ADDR(.bootstrap)) ALIGN(4096) {
    KEEP(*(.text.boot))
    __bootstrap_content_end = .;
    . = ALIGN(4096);
  } :bootstrap
  /* NOLOAD reserves RAM but emits no section payload. boot.S explicitly
   * clears/fills this bounded table storage; the raw firmware loader does not
   * provide an ELF loader's BSS-zeroing service.
   */
  .boot_tables (NOLOAD) : AT(ADDR(.boot_tables)) ALIGN(4096) {
    *(.boot.tables)
    . = ALIGN(4096);
  } :bootdata
  __bootstrap_phys_end = .;
  /* From here, ordinary references resolve directly to high kernel VAs.
   * The preceding input .text.boot has already been consumed, so the
   * .text.* wildcard below does not collect it a second time.
   */
  . = KERNEL_BASE + __bootstrap_phys_end;
  __kernel_start = .;
  .text ALIGN(4096) : AT(ADDR(.text) - KERNEL_BASE) ALIGN(4096) {
    __text_start = .;
    *(.text .text.*)
    __text_content_end = .;
    . = ALIGN(4096);
    __text_end = .;
  } :text
  /* Place the shared user instructions after kernel text physically, but
   * give them their genuine low user VMA. EL0 cannot call high kernel C.
   * Its high RAM alias is protected RO/XN; only a user root executes it.
   */
  __el0_code_phys = LOADADDR(.text) + SIZEOF(.text);
  .el0_text __el0_code_phys : AT(__el0_code_phys) ALIGN(4096) {
    __el0_text_start = .;
    KEEP(*(.el0.text))
    __el0_content_end = .;
    . = __el0_text_start + 4096;
    __el0_text_end = .;
  } :user
  /* Resume high VMAs after that one user page. Constants, initialized
   * pointers, writable globals and zero-initialized globals are all high.
   */
  . = KERNEL_BASE + __el0_text_end;
  .rodata ALIGN(4096) : AT(ADDR(.rodata) - KERNEL_BASE) ALIGN(4096) {
    __rodata_start = .;
    *(.rodata .rodata.*)
    . = ALIGN(4096);
    __app_payload_start = .;
    KEEP(*(.app.payload))
    __app_payload_end = .;
    __rodata_content_end = .;
    . = ALIGN(4096);
    __rodata_end = .;
  } :rodata
  .data ALIGN(4096) : AT(ADDR(.data) - KERNEL_BASE) ALIGN(4096) {
    __data_start = .;
    *(.data .data.*)
    __data_content_end = .;
    . = ALIGN(4096);
    __data_end = .;
  } :data
  /* These bytes occupy physical RAM but are not in kernel8.img. boot.S
   * zeros __bss_phys_start..end before any C runs. COMMON collects any
   * tentative definitions emitted by a compiler using that ELF convention.
   */
  .bss ALIGN(4096) (NOLOAD) : AT(ADDR(.bss) - KERNEL_BASE) ALIGN(4096) {
    __bss_start = .;
    __upper_tables_start = .;
    KEEP(*(.bss.kernel_upper_tables))
    __upper_tables_end = .;
    *(.bss .bss.*) *(COMMON)
    __bss_content_end = .;
    . = ALIGN(4096);
    __bss_end = .;
  } :data
  /* A downward-growing 16 KiB kernel stack. _top is the exclusive upper
   * bound and initial SP; the bootstrap later uses its high VA permanently.
   * Reserving a NOLOAD stack does not clear it or create a stack frame.
   */
  .stack ALIGN(4096) (NOLOAD) : AT(ADDR(.stack) - KERNEL_BASE) ALIGN(4096) {
    __stack_bottom = .; . += 16384; __stack_top = .;
  } :data
  /* Distinct physical backing extents, excluded from page allocation by
   * the image reservation. Contexts use the same VAs and private backing.
   * These symbols are high CPU aliases; admission clears complete extents.
   */
  .user_stacks ALIGN(4096) (NOLOAD) :
      AT(ADDR(.user_stacks) - KERNEL_BASE) ALIGN(4096) {
    __el0_stack_bottom = .; . += EL0_STACK_BYTES; __el0_stack_top = .;
    __el0_stack1_bottom = .; . += EL0_STACK_BYTES; __el0_stack1_top = .;
  } :data
  .user_data ALIGN(4096) (NOLOAD) :
      AT(ADDR(.user_data) - KERNEL_BASE) ALIGN(4096) {
    __app_data0_start = .; . += EL0_APP_DATA_BYTES; __app_data0_end = .;
    __app_data1_start = .; . += EL0_APP_DATA_BYTES; __app_data1_end = .;
  } :data
  __kernel_end = .;
  /* Numeric PA contracts for boot, reservations and intentional fault
   * targets. Subtraction is valid here because these named objects have
   * the explicit VMA/LMA relation above; it is not a general pointer rule.
   * The physical image extent includes all NOLOAD storage, not just bytes
   * present in the raw file. The idle root is a zero page in kernel BSS.
   */
  __image_phys_end = __kernel_end - KERNEL_BASE;
  /* Numeric byte counts, not pointers. Exclude trailing section page
   * padding; include internal alignment, tables and full stack capacity.
   * Shared EL0 diagnostic code/backing belongs to this static image.
   */
  __kernel_code_bytes = ABSOLUTE(
      (__bootstrap_content_end - ADDR(.bootstrap)) +
      (__text_content_end - ADDR(.text)) +
      (__el0_content_end - ADDR(.el0_text)) + __app_code_bytes);
  __kernel_data_bytes = ABSOLUTE(
      (__rodata_content_end - ADDR(.rodata)) -
      (__app_payload_end - __app_payload_start) +
      __app_constants_bytes + __app_template_bytes +
      (__data_content_end - ADDR(.data)) +
      (__bss_content_end - ADDR(.bss)) + SIZEOF(.boot_tables) +
      SIZEOF(.stack) + SIZEOF(.user_stacks) + SIZEOF(.user_data));
  __bss_phys_start = __bss_start - KERNEL_BASE;
  __bss_phys_end = __bss_end - KERNEL_BASE;
  __stack_top_phys = __stack_top - KERNEL_BASE;
  __fdt_pointer_phys = firmware_fdt_address - KERNEL_BASE;
  __boot_upper_phys = boot_upper;
  __boot_ram_l2_phys = boot_ram_l2;
  __boot_protected_l3_phys = boot_protected_l3;
  __idle_root_phys = kernel_idle_root - KERNEL_BASE;
#if ORGOS_DEVELOPMENT
  __kernel_canary_phys = el0_test_kernel_canary - KERNEL_BASE;
#endif
  __image_capacity = KERNEL_IMAGE_LIMIT;
  __image_l3_capacity = KERNEL_IMAGE_L3_CAPACITY;
  __ram_l3_capacity = KERNEL_RAM_L3_CAPACITY;
  __upper_table_capacity = KERNEL_UPPER_TABLE_CAPACITY;
  __image_protected_blocks = (__image_phys_end - 1) /
      KERNEL_IMAGE_BLOCK_SIZE + 1;
  __image_protected_end = __image_protected_blocks * KERNEL_IMAGE_BLOCK_SIZE;
  /* Fail the link rather than silently outgrowing boot.S's assumptions:
   * protected per-page mappings cover the bounded image prefix, user
   * code is one page, and VBAR requires sixteen aligned 128-byte slots.
   */
  ASSERT(__kernel_code_bytes + __kernel_data_bytes <=
         __image_phys_end - __image_phys_start, "Kernel memory accounting")
  ASSERT(_start == 0x80000, "Firmware entry moved")
  ASSERT(SIZEOF(.bootstrap) == 4096, "Bootstrap code exceeds one page")
  ASSERT(__image_phys_end > __image_phys_start &&
         __image_phys_end <= KERNEL_IMAGE_LIMIT, "Physical image capacity")
  ASSERT(__image_protected_blocks > 0 &&
         __image_protected_blocks <= KERNEL_IMAGE_L3_CAPACITY,
         "Protected L3 capacity")
  ASSERT(SIZEOF(.boot_tables) == KERNEL_BOOT_TABLE_PAGES * 4096 &&
         boot_tables_end - boot_tables_start == SIZEOF(.boot_tables),
         "Bootstrap table capacity")
  ASSERT(__upper_tables_end - __upper_tables_start ==
         KERNEL_UPPER_TABLE_CAPACITY * 4096, "Permanent table capacity")
  ASSERT((__image_phys_end & 4095) == 0 &&
         (__image_protected_end & (KERNEL_IMAGE_BLOCK_SIZE - 1)) == 0,
         "Protected extent alignment")
  ASSERT(LOADADDR(.text) >= LOADADDR(.boot_tables) + SIZEOF(.boot_tables) &&
         LOADADDR(.el0_text) >= LOADADDR(.text) + SIZEOF(.text) &&
         LOADADDR(.rodata) >= LOADADDR(.el0_text) + SIZEOF(.el0_text) &&
         __data_start >= __rodata_end && __bss_start >= __data_end &&
         __stack_bottom >= __bss_end && __el0_stack_bottom >= __stack_top &&
         __app_data0_start >= __el0_stack1_top,
         "Physical section order")
  ASSERT(__el0_text_end - __el0_text_start == 4096, "EL0 code size")
  ASSERT((__app_payload_start & 4095) == 0, "Application payload alignment")
  ASSERT(__app_payload_end - __app_payload_start ==
         __app_immutable_bytes + __app_template_bytes,
         "Application payload extent")
  ASSERT(SIZEOF(.stack) == 16384, "Kernel stack capacity")
  ASSERT(EL0_CONTEXT_COUNT == 2 && EL0_STACK_BYTES == 4096 &&
         SIZEOF(.user_stacks) == EL0_CONTEXT_COUNT * EL0_STACK_BYTES &&
         __el0_stack_top == __el0_stack1_bottom &&
         __el0_stack1_top - __el0_stack_bottom ==
             EL0_CONTEXT_COUNT * EL0_STACK_BYTES,
         "Private stack capacity/order")
  ASSERT(SIZEOF(.user_data) == EL0_CONTEXT_COUNT * EL0_APP_DATA_BYTES &&
         __app_data0_end - __app_data0_start == EL0_APP_DATA_BYTES &&
         __app_data1_end - __app_data1_start == EL0_APP_DATA_BYTES &&
         __app_data0_end == __app_data1_start &&
         (__app_data0_start & (EL0_APP_PAGE_SIZE - 1)) == 0 &&
         (__app_data1_start & (EL0_APP_PAGE_SIZE - 1)) == 0,
         "Private application data capacity/alignment/order")
  ASSERT((exception_vectors & 2047) == 0, "VBAR alignment")
  ASSERT(exception_vector_table_end - exception_vectors == 2048,
         "Vector slots")
  /* No runtime unwinder/note consumer is implemented in this raw image. */
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
