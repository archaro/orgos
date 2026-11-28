// Low-linked code loads this immutable manifest as DATA. Absolute link
// relocations here encode high VMAs and explicit low LMAs; no far ADRP/BL.
.section .rodata.fixed_manifest, "a"
.balign 8
.global mmu_fixed_link_layout
.type mmu_fixed_link_layout, %object
mmu_fixed_link_layout:
  .quad __fixed_text_start, __fixed_code_end, mmu_fixed_outer
  .quad mmu_fixed_outer_site, mmu_fixed_middle_site, mmu_fixed_leaf_site
  .quad mmu_fixed_outer, __fixed_code_end
  .quad mmu_fixed_middle, mmu_fixed_outer
  .quad mmu_fixed_leaf, mmu_fixed_middle
  .quad mmu_c_call_return, mmu_fixed_inputs, mmu_fixed_output
  .quad __fixed_text_lma, __fixed_text_lma + 4096
  .quad __fixed_ro_lma, __fixed_ro_lma + 4096
  .quad __fixed_rw_lma, __fixed_rw_lma + 4096
.size mmu_fixed_link_layout, . - mmu_fixed_link_layout
