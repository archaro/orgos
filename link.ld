
ENTRY(_start)

/*
 * ELF program headers.
 *
 * These describe the intended access permissions
 * of the loadable portions of the kernel.
 *
 * PF_X = 1
 * PF_W = 2
 * PF_R = 4
 */
PHDRS
{
  text   PT_LOAD FLAGS(5);  /* Read + execute */
  el0    PT_LOAD FLAGS(5);  /* EL0 read + execute, separate pages */
  rodata PT_LOAD FLAGS(4);  /* Read only */
  data   PT_LOAD FLAGS(6);  /* Read + write */
  fixed_text PT_LOAD FLAGS(5);
  fixed_ro   PT_LOAD FLAGS(4);
  fixed_data PT_LOAD FLAGS(6);
}

/* Fixed virtual offset; all existing layout symbols remain physical/low. */
MMU_FIXED_BASE = 0xffffff8000000000;

SECTIONS
{
  . = 0x80000;

  __kernel_start = .;

  /*
   * Executable kernel code.
   *
   * Includes bootstrap, exception vectors,
   * ordinary C functions and MMU activation.
   */
  __text_start = .;
  .bootstrap : AT(ADDR(.bootstrap))
  {
    __bootstrap_start = .;
    KEEP(*(.text.boot))
    __bootstrap_end = .;
  } :text

  .text ALIGN(16) : AT(ADDR(.text))
  {
    . = ALIGN(16);
    __c_island_start = .;
    KEEP(*(.h2_c.text))
    __c_island_end = .;
    *(.text .text.*)
    . = ALIGN(4096);
  } :text

  __fixed_text_lma = .;
  .fixed_text (MMU_FIXED_BASE + __fixed_text_lma) :
    AT(__fixed_text_lma) ALIGN(4096)
  {
    __fixed_text_start = .;
    KEEP(*(.fixed.text))
    __fixed_code_end = .;
    . = ALIGN(16);
    __runtime_start = .;
    KEEP(*(.foreground.entry))
    KEEP(*(.foreground.text))
    __runtime_end = .;
    . = ALIGN(4096);
    __fixed_text_end = .;
  } :fixed_text
  __runtime_lma = LOADADDR(.fixed_text) +
                  (__runtime_start - ADDR(.fixed_text));
  __text_end = LOADADDR(.fixed_text) + SIZEOF(.fixed_text);
  . = __text_end;

  .el0_text ALIGN(4096) : AT(ADDR(.el0_text))
  {
    __el0_text_start = .;
    KEEP(*(.el0.text))
    . = ALIGN(4096);
    __el0_text_end = .;
  } :el0

  .rodata ALIGN(4096) : AT(ADDR(.rodata))
  {
    __rodata_start = .;
    *(.rodata .rodata.*)
    . = ALIGN(4096);
  } :rodata

  __fixed_ro_lma = .;
  .fixed_ro (MMU_FIXED_BASE + __fixed_ro_lma) : AT(__fixed_ro_lma) ALIGN(4096)
  {
    __fixed_ro_start = .;
    KEEP(*(.fixed.rodata))
    KEEP(*(.foreground.services))
    . = ALIGN(4096);
    __fixed_ro_end = .;
  } :fixed_ro
  __runtime_services_lma = LOADADDR(.fixed_ro) +
                          (kernel_runtime_services - ADDR(.fixed_ro));
  __rodata_end = LOADADDR(.fixed_ro) + SIZEOF(.fixed_ro);
  . = __rodata_end;

  __data_start = .;
  __fixed_rw_lma = .;
  .fixed_data (MMU_FIXED_BASE + __fixed_rw_lma) : AT(__fixed_rw_lma) ALIGN(4096)
  {
    __fixed_rw_start = .;
    KEEP(*(.fixed.data))
    . = ALIGN(4096);
    __fixed_rw_end = .;
  } :fixed_data
  . = LOADADDR(.fixed_data) + SIZEOF(.fixed_data);

  .data ALIGN(4096) : AT(ADDR(.data))
  {
    *(.data .data.*)
    . = ALIGN(4096);
    __data_end = .;
  } :data

  .bss ALIGN(4096) (NOLOAD) : AT(ADDR(.bss))
  {
    __bss_start = .;
    *(.bss .bss.*)
    *(COMMON)
    . = ALIGN(4096);
    __bss_end = .;
  } :data

  .stack ALIGN(4096) (NOLOAD) : AT(ADDR(.stack))
  {
    __stack_bottom = .;
    . += 16384;
    __stack_top = .;
  } :data
  .el0_stack ALIGN(4096) (NOLOAD) : AT(ADDR(.el0_stack))
  {
    __el0_stack_bottom = .;
    . += 4096;
    __el0_stack_top = .;
  } :data
  .el0_stack1 ALIGN(4096) (NOLOAD) : AT(ADDR(.el0_stack1))
  {
    __el0_stack1_bottom = .;
    . += 4096;
    __el0_stack1_top = .;
  } :data
  . = ALIGN(4096);
  __kernel_end = .;

  ASSERT((exception_vectors & 2047) == 0,
         "Exception vectors require 2 KiB alignment")
  ASSERT(exception_vector_table_end - exception_vectors == 2048,
         "Exception table must contain sixteen 128-byte slots")

  ASSERT(__el0_text_end - __el0_text_start == 4096,
         "EL0 diagnostic must occupy exactly one code page")

  /*
   * The initial kernel page table covers
   * only the lowest 2 MiB at page granularity.
   *
   * Fail at link time if the kernel grows
   * beyond that region.
   */
  ASSERT(__c_island_end > __c_island_start &&
         __c_island_end - __c_island_start <= 2048,
         "C execution island exceeds its bounded region")
  ASSERT(_start == 0x80000 && __bootstrap_start == _start,
         "Firmware entry must remain physical 0x80000")
  ASSERT(SIZEOF(.fixed_text) == 4096 && SIZEOF(.fixed_ro) == 4096 &&
         SIZEOF(.fixed_data) == 4096,
         "Fixed component requires one page per permission class")
  ASSERT(__fixed_code_end > __fixed_text_start &&
         __fixed_code_end - __fixed_text_start <= 2048,
         "Fixed C component exceeds bounded code budget")
  ASSERT(ADDR(.fixed_text) == MMU_FIXED_BASE + LOADADDR(.fixed_text) &&
         ADDR(.fixed_ro) == MMU_FIXED_BASE + LOADADDR(.fixed_ro) &&
         ADDR(.fixed_data) == MMU_FIXED_BASE + LOADADDR(.fixed_data),
         "Fixed VMA/LMA offset mismatch")
  ASSERT(__runtime_end > __runtime_start &&
         __runtime_end - __runtime_start <= 2048,
         "Foreground component exceeds bounded region")
  ASSERT(__kernel_end <= 0x200000, "Kernel exceeds initial L3 mapping")

  /DISCARD/ :
  {
    *(.comment)
    *(.note*)
    *(.eh_frame*)
  }
}

