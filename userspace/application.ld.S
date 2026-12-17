/* Preprocessed with src/el0_layout.h; no independent address constants. */
ENTRY(APPLICATION_ENTRY)
PHDRS {
  text PT_LOAD FLAGS(5);
  rodata PT_LOAD FLAGS(4);
  data PT_LOAD FLAGS(6);
}
SECTIONS {
  /* These numeric contracts also let the checker read the CPP result. */
  __layout_page_size = EL0_APP_PAGE_SIZE;
  __layout_text_start = EL0_APP_TEXT_VA;
  __layout_text_end = EL0_APP_TEXT_TOP;
  __layout_rodata_start = EL0_APP_RODATA_VA;
  __layout_rodata_end = EL0_APP_RODATA_TOP;
  __layout_data_start = EL0_APP_DATA_VA;
  __layout_data_end = EL0_APP_DATA_TOP;
  __layout_stack_start = EL0_STACK_VA;
  __layout_stack_end = EL0_STACK_TOP;
  __layout_guard_start = EL0_STACK_GUARD_VA;

  ASSERT(EL0_APP_PAGE_SIZE == 4096 && EL0_STACK_BYTES == EL0_APP_PAGE_SIZE &&
         EL0_STACK_GUARD_VA + EL0_APP_PAGE_SIZE == EL0_STACK_VA &&
         EL0_STACK_TOP <= EL0_APP_TEXT_VA &&
         EL0_APP_TEXT_TOP <= EL0_APP_RODATA_VA &&
         EL0_APP_RODATA_TOP <= EL0_APP_DATA_VA &&
         EL0_APP_DATA_TOP - EL0_STACK_VA <= 0x200000,
         "Application user-window geometry")

  .text EL0_APP_TEXT_VA : AT(0) ALIGN(EL0_APP_PAGE_SIZE) {
    __app_text_start = .;
    KEEP(*(.text.entry))
    *(.text .text.*)
    __app_text_end = .;
    . = ALIGN(EL0_APP_PAGE_SIZE);
  } :text =0
  .rodata EL0_APP_RODATA_VA : AT(SIZEOF(.text)) ALIGN(EL0_APP_PAGE_SIZE) {
    __app_rodata_start = .;
    KEEP(*(.rodata.backing))
    *(.rodata .rodata.*)
    __app_rodata_end = .;
    . = MAX(ALIGN(EL0_APP_PAGE_SIZE),
            __app_rodata_start + EL0_APP_PAGE_SIZE);
  } :rodata =0
  .data EL0_APP_DATA_VA : AT(SIZEOF(.text) + SIZEOF(.rodata)) {
    __app_data_start = .;
    *(.data .data.*)
    __app_data_end = .;
  } :data
  .bss (NOLOAD) : {
    __app_bss_start = .;
    *(.bss .bss.*) *(COMMON)
    __app_bss_end = .;
    // Reservation padding is not logical BSS and emits no template bytes.
    . = MAX(ABSOLUTE(.), EL0_APP_DATA_TOP);
  } :data
  ASSERT(__app_text_end > __app_text_start &&
         ADDR(.text) + SIZEOF(.text) <= EL0_APP_TEXT_TOP,
         "Application text capacity")
  ASSERT(SIZEOF(.rodata) > 0 &&
         ADDR(.rodata) + SIZEOF(.rodata) <= EL0_APP_RODATA_TOP,
         "Application constants capacity")
  ASSERT(__app_bss_end <= EL0_APP_DATA_TOP, "Application data/BSS capacity")
  /* GNU ld synthesizes these even for an ordinary static link. Name them
   * so empty sections are allowed, but reject any actual dependency. */
  /* GNU ld may synthesise an empty text-relocation output while resolving
   * references to linked section boundaries. It must remain empty. */
  .rela.text : { *(.rela.text .rela.text.*) } :NONE
  ASSERT(SIZEOF(.rela.text) == 0, "Application retains text relocations")
  .iplt : { *(.iplt) } :NONE
  .rela.iplt : { *(.rela.iplt) } :NONE
  .igot.plt : { *(.igot.plt) } :NONE
  ASSERT(SIZEOF(.iplt) == 0 && SIZEOF(.rela.iplt) == 0 &&
         SIZEOF(.igot.plt) == 0, "Application requires indirect PLT")
  /* Only known nonallocated compiler annotations are discarded. Unknown
   * sections are rejected by --orphan-handling=error, not hidden here. */
  /DISCARD/ : { *(.comment) *(.note.GNU-stack) }
}
