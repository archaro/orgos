#pragma once
#include "kernel_map.h"
#include "kernel_roots.h"
static uint64_t mmu_pages[4][11][512] __attribute__((aligned(4096)));
static mmu_table_ref_t mmu_refs[4][11];
static mmu_address_space_t test_spaces[4];
static kernel_roots_t lower_owner;
static struct { uint64_t ttbr0,ttbr1,tcr,sp; } live;
#define selected_root live.ttbr0
static bool activation_failed, mmu_locked;
static unsigned int lower_writes;
static const kernel_layout_t mmu_layout = {
  .kernel = {0x80000,0x1b6000}, .text = {0x90000,0x100000},
  .el0_text = {0x100000,0x101000}, .rodata = {0x101000,0x102000},
  .data = {0x102000,0x103000}, .bss = {0x103000,0x1b0000},
  .stack = {0x1b0000,0x1b4000},
  .el0_stack = {{0x1b4000,0x1b5000},{0x1b5000,0x1b6000}}
};
static const physmem_map_t fixture_ram = {
  .bank_count=1, .banks={{0,0x8000000}}
};
uint64_t kernel_root_lock(void) { assert(!mmu_locked); mmu_locked=true; return 0x340; }
void kernel_root_unlock(uint64_t f) { assert(f==0x340); mmu_locked=false; }
bool kernel_root_hw_valid(paddr_t expected) {
  return !activation_failed && selected_root==expected &&
      live.ttbr1==test_spaces[3].root_physical && live.tcr==MMU_TCR_DUAL_4K &&
      kernel_upper_valid(&test_spaces[3],&fixture_ram,&mmu_layout) &&
      kernel_user_valid(&test_spaces[1],&mmu_layout,0) &&
      kernel_user_valid(&test_spaces[2],&mmu_layout,1);
}
void kernel_root_write(paddr_t root) { assert(mmu_locked); selected_root=root; lower_writes++; }
__attribute__((noreturn)) void kernel_root_fatal(void) { __builtin_trap(); }
const mmu_address_space_t *mmu_kernel_address_space(void) { return &test_spaces[0]; }
const mmu_address_space_t *mmu_context_address_space(unsigned int id) {
  return id<2 ? &test_spaces[id+1] : NULL;
}
paddr_t mmu_current_root(void) { return selected_root; }
bool mmu_user_mappings_ready(void) { return kernel_root_hw_valid(selected_root); }
bool mmu_activate_address_space(const mmu_address_space_t *s) {
  return kernel_roots_select(&lower_owner,s);
}
bool mmu_restore_kernel_space(void) { return mmu_activate_address_space(&test_spaces[0]); }
static void mmu_fixture_init(void) {
  for (unsigned int s=0;s<4;s++) {
    unsigned int n=s==3 ? 11 : s ? 5 : 1;
    for (unsigned int t=0;t<n;t++)
      mmu_refs[s][t]=(mmu_table_ref_t){mmu_pages[s][t],
        0x110000+(s*13+t)*4096,
        t==0 ? 1U : s==3 ? (t==10 ? 3U : 2U) : (t==2 || t==4 ? 3U : 2U)};
    if (s==3) assert(kernel_upper_build(&test_spaces[s],mmu_refs[s],&fixture_ram,&mmu_layout));
    else if (s) assert(kernel_user_build(&test_spaces[s],mmu_refs[s],&mmu_layout,s-1));
    else {
      assert(mmu_space_init(&test_spaces[0],MMU_GEOMETRY_4K_36BIT,mmu_refs[0],1,mmu_refs[0][0].physical));
      assert(mmu_space_seal(&test_spaces[0]));
    }
  }
  test_spaces[0].state=MMU_SPACE_ACTIVE;
  test_spaces[3].state=MMU_SPACE_ACTIVE;
  lower_owner=(kernel_roots_t){.spaces={&test_spaces[0],&test_spaces[1],&test_spaces[2]},.active=&test_spaces[0]};
  live.ttbr0=test_spaces[0].root_physical; live.ttbr1=test_spaces[3].root_physical;
  live.tcr=MMU_TCR_DUAL_4K; live.sp=MMU_TTBR1_BASE+0x1b3000;
}
static void mmu_fixture_check(void) {
  assert(!mmu_locked && lower_writes && selected_root==test_spaces[0].root_physical);
  assert(kernel_root_hw_valid(selected_root));
}
