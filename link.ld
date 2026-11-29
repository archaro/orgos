ENTRY(_start)
PHDRS {
  bootstrap PT_LOAD FLAGS(5);
  bootdata PT_LOAD FLAGS(6);
  user PT_LOAD FLAGS(5);
  text PT_LOAD FLAGS(5);
  rodata PT_LOAD FLAGS(4);
  data PT_LOAD FLAGS(6);
}
KERNEL_BASE = 0xffffff8000000000;
SECTIONS {
  . = 0x80000;
  __image_phys_start = .;
  .bootstrap : AT(ADDR(.bootstrap)) ALIGN(4096) {
    KEEP(*(.text.boot))
    . = ALIGN(4096);
  } :bootstrap
  .boot_tables (NOLOAD) : AT(ADDR(.boot_tables)) ALIGN(4096) {
    *(.boot.tables)
    . = ALIGN(4096);
  } :bootdata
  __bootstrap_phys_end = .;
  . = KERNEL_BASE + __bootstrap_phys_end;
  __kernel_start = .;
  .text ALIGN(4096) : AT(ADDR(.text) - KERNEL_BASE) ALIGN(4096) {
    __text_start = .;
    *(.text .text.*)
    . = ALIGN(4096);
    __text_end = .;
  } :text
  __el0_code_phys = LOADADDR(.text) + SIZEOF(.text);
  .el0_text __el0_code_phys : AT(__el0_code_phys) ALIGN(4096) {
    __el0_text_start = .;
    KEEP(*(.el0.text))
    . = ALIGN(4096);
    __el0_text_end = .;
  } :user
  . = KERNEL_BASE + __el0_text_end;
  .rodata ALIGN(4096) : AT(ADDR(.rodata) - KERNEL_BASE) ALIGN(4096) {
    __rodata_start = .;
    *(.rodata .rodata.*)
    . = ALIGN(4096);
    __rodata_end = .;
  } :rodata
  .data ALIGN(4096) : AT(ADDR(.data) - KERNEL_BASE) ALIGN(4096) {
    __data_start = .;
    *(.data .data.*)
    . = ALIGN(4096);
    __data_end = .;
  } :data
  .bss ALIGN(4096) (NOLOAD) : AT(ADDR(.bss) - KERNEL_BASE) ALIGN(4096) {
    __bss_start = .;
    *(.bss .bss.*) *(COMMON)
    . = ALIGN(4096);
    __bss_end = .;
  } :data
  .stack ALIGN(4096) (NOLOAD) : AT(ADDR(.stack) - KERNEL_BASE) ALIGN(4096) {
    __stack_bottom = .; . += 16384; __stack_top = .;
  } :data
  .user_stacks ALIGN(4096) (NOLOAD) :
      AT(ADDR(.user_stacks) - KERNEL_BASE) ALIGN(4096) {
    __el0_stack_bottom = .; . += 4096; __el0_stack_top = .;
    __el0_stack1_bottom = .; . += 4096; __el0_stack1_top = .;
  } :data
  __kernel_end = .;
  __image_phys_end = __kernel_end - KERNEL_BASE;
  __bss_phys_start = __bss_start - KERNEL_BASE;
  __bss_phys_end = __bss_end - KERNEL_BASE;
  __stack_top_phys = __stack_top - KERNEL_BASE;
  __fdt_pointer_phys = firmware_fdt_address - KERNEL_BASE;
  __boot_upper_phys = boot_upper;
  __idle_root_phys = kernel_idle_root - KERNEL_BASE;
  __kernel_canary_phys = el0_test_kernel_canary - KERNEL_BASE;
  ASSERT(_start == 0x80000, "Firmware entry moved")
  ASSERT(SIZEOF(.bootstrap) == 4096, "Bootstrap code exceeds one page")
  ASSERT(__image_phys_end <= 0x200000, "Physical image exceeds initial L3")
  ASSERT(__el0_text_end - __el0_text_start == 4096, "EL0 code size")
  ASSERT((exception_vectors & 2047) == 0, "VBAR alignment")
  ASSERT(exception_vector_table_end - exception_vectors == 2048,
         "Vector slots")
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
