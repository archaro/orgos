#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include "kernel_map.h"
#include "kernel_roots.h"
#include "kernel_address.h"

static uint64_t pages[4][11][512] __attribute__((aligned(4096)));
static mmu_table_ref_t refs[4][11];
static mmu_address_space_t spaces[4];
static kernel_roots_t roots;
static physmem_map_t memory = {.bank_count=2,
  .banks={{0,0x8000000},{0x100000000ULL,0x4000000}}};
static const kernel_layout_t layout = {
  .kernel={0x80000,0x1b6000}, .text={0x90000,0x100000},
  .el0_text={0x100000,0x101000}, .rodata={0x101000,0x102000},
  .data={0x102000,0x103000}, .bss={0x103000,0x1b0000},
  .stack={0x1b0000,0x1b4000},
  .el0_stack={{0x1b4000,0x1b5000},{0x1b5000,0x1b6000}}
};
static uint64_t ttbr0, ttbr1, tcr, vbar, flags;
static unsigned int writes;
static bool locked, corrupt_write;
static jmp_buf fatal;
uint64_t kernel_root_lock(void) { assert(!locked); locked=true; return flags; }
void kernel_root_unlock(uint64_t f) { assert(locked && f==flags); locked=false; }
bool kernel_root_hw_valid(paddr_t expected) {
  return ttbr0==expected && ttbr1==spaces[3].root_physical &&
      tcr==MMU_TCR_DUAL_4K && vbar==KERNEL_BASE+0x90800 &&
      kernel_upper_valid(&spaces[3],&memory,&layout) &&
      kernel_idle_valid(&spaces[0]) &&
      kernel_user_valid(&spaces[1],&layout,0) &&
      kernel_user_valid(&spaces[2],&layout,1);
}
void kernel_root_write(paddr_t root) {
  assert(locked); ttbr0=root; writes++;
  if (corrupt_write) ttbr1 ^= 4096;
}
__attribute__((noreturn)) void kernel_root_fatal(void) { longjmp(fatal,1); }
static void setup(void) {
  memset(spaces,0,sizeof(spaces));
  for (unsigned int s=0;s<4;s++) {
    unsigned int n=s==3 ? 11 : s ? 5 : 1;
    for (unsigned int t=0;t<n;t++) refs[s][t]=(mmu_table_ref_t){pages[s][t],
      0x110000+(s*13+t)*4096, t==0 ? 1U : s==3 ? (t==10 ? 3U : 2U) :
      (t==2 || t==4 ? 3U : 2U)};
    if (s==3) assert(kernel_upper_build(&spaces[s],refs[s],&memory,&layout));
    else if (s) assert(kernel_user_build(&spaces[s],refs[s],&layout,s-1));
    else {
      assert(mmu_space_init(&spaces[0],MMU_GEOMETRY_4K_36BIT,refs[0],1,refs[0][0].physical));
      assert(mmu_space_seal(&spaces[0]));
    }
  }
  spaces[0].state=spaces[3].state=MMU_SPACE_ACTIVE;
  roots=(kernel_roots_t){.spaces={&spaces[0],&spaces[1],&spaces[2]},.active=&spaces[0]};
  ttbr0=spaces[0].root_physical; ttbr1=spaces[3].root_physical;
  tcr=MMU_TCR_DUAL_4K; vbar=KERNEL_BASE+0x90800;
  writes=0; locked=corrupt_write=false; flags=0x340;
}
static mmu_descriptor_info_t inspect(unsigned int s, uint64_t va) {
  mmu_descriptor_info_t info;
  assert(mmu_space_inspect(&spaces[s],va,&info)); return info;
}
int main(void) {
  setup();
  assert(kernel_root_hw_valid(ttbr0) && kernel_roots_valid(&roots));
  spaces[1].state=MMU_SPACE_ACTIVE;
  assert(!kernel_roots_select(&roots,&spaces[0]) && writes==0);
  spaces[1].state=MMU_SPACE_SEALED;
  mmu_address_space_t *saved=roots.spaces[2];
  roots.spaces[2]=roots.spaces[1];
  assert(!kernel_roots_select(&roots,&spaces[1]) && writes==0);
  roots.spaces[2]=saved;
  const paddr_t physical[] = {0x80000,0x90000,0x100000,0x101000,
                             0x110000,0x1b0000,0x100001000ULL};
  for (unsigned int i=0;i<sizeof(physical)/sizeof(physical[0]);i++) {
    mmu_descriptor_info_t d=inspect(3,KERNEL_BASE+physical[i]);
    assert(d.physical_address==physical[i] && !(d.access_permissions&1));
    assert(d.pxn == (i != 1) && d.uxn && d.attr_index==MMU_ATTR_NORMAL_WB);
    for (unsigned int s=0;s<3;s++) {
      d=inspect(s,physical[i]);
      assert(d.kind==(s && physical[i]==0x100000 ? MMU_DESC_PAGE : MMU_DESC_UNMAPPED));
    }
  }
  mmu_descriptor_info_t io=inspect(3,KERNEL_BASE+0xfd500000);
  assert(io.attr_index==MMU_ATTR_DEVICE && io.pxn && io.uxn && io.access_permissions==0);
  io=inspect(3,KERNEL_BASE+0x600000000ULL);
  assert(io.physical_address==0x600000000ULL && io.attr_index==MMU_ATTR_DEVICE);
  for (unsigned int s=1;s<3;s++) {
    mmu_descriptor_info_t d=inspect(s,EL0_STACK_VA);
    assert(d.physical_address==layout.el0_stack[s-1].start && d.access_permissions==1);
    assert(d.pxn && d.uxn);
  }
  // Reject malformed physical inventory and registrations before use.
  const physmem_map_t invalid_ram[] = {
    {.bank_count=0},
    {.bank_count=1, .banks={{0,1}}},
    {.bank_count=1, .banks={{4096,MMU_BLOCK_SIZE}}},
    {.bank_count=1, .banks={{0,0x100000000ULL}}},
    {.bank_count=2, .banks={{0,0x4000000},{MMU_BLOCK_SIZE,MMU_BLOCK_SIZE}}},
    {.bank_count=1, .banks={{8ULL<<30,MMU_BLOCK_SIZE}}},
    {.bank_count=1, .banks={{0,UINT64_MAX}}},
    {.bank_count=1, .banks={{MMU_BLOCK_SIZE,MMU_BLOCK_SIZE}}}
  };
  static uint64_t snapshot[11][512];
  memcpy(snapshot,pages[3],sizeof(snapshot));
  for (unsigned int i=0;i<sizeof(invalid_ram)/sizeof(invalid_ram[0]);i++) {
    mmu_address_space_t rejected={0};
    assert(!kernel_upper_build(&rejected,refs[3],&invalid_ram[i],&layout));
    assert(rejected.state==MMU_SPACE_EMPTY);
    assert(!memcmp(snapshot,pages[3],sizeof(snapshot)));
  }
  paddr_t table_pa=refs[3][10].physical;
  refs[3][10].physical=0x8000000; // Outside all described RAM banks.
  mmu_address_space_t rejected={0};
  assert(!kernel_upper_build(&rejected,refs[3],&memory,&layout));
  assert(!memcmp(snapshot,pages[3],sizeof(snapshot)));
  refs[3][10].physical=table_pa;
  kernel_layout_t bad_layout=layout;
  bad_layout.bss.end=bad_layout.bss.start;
  assert(!kernel_user_valid(&spaces[1],&bad_layout,0));
  paddr_t saved_pa=refs[1][1].physical;
  refs[1][1].physical=layout.bss.end;
  assert(!kernel_user_valid(&spaces[1],&layout,0));
  refs[1][1].physical=saved_pa;
  spaces[1].geometry.va_bits--;
  assert(!kernel_user_valid(&spaces[1],&layout,0));
  spaces[1].geometry.va_bits++;
  // Every descriptor role rejects an injected extra link/leaf/permission.
  for (unsigned int s=0;s<4;s++) {
    unsigned int n=s==3 ? 11 : s ? 5 : 1;
    for (unsigned int t=0;t<n;t++)
      for (unsigned int edge=0;edge<2;edge++) {
        unsigned int i=edge ? 511 : 0;
        pages[s][t][i] ^= 1;
        assert(!kernel_root_hw_valid(ttbr0));
        pages[s][t][i] ^= 1;
      }
  }
  const uint64_t changes[]={1ULL<<6,1ULL<<7,1ULL<<53,1ULL<<54,
                            1ULL<<10,1ULL<<8,1ULL<<2,4096};
  for (unsigned int s=1;s<4;s++)
    for (unsigned int bit=0;bit<sizeof(changes)/sizeof(changes[0]);bit++) {
      unsigned int t=s==3 ? 10 : 2, i=s==3 ? 0x90 : 0x100;
      pages[s][t][i] ^= changes[bit];
      assert(!kernel_root_hw_valid(ttbr0)); pages[s][t][i] ^= changes[bit];
    }
  for (unsigned int mask=0;mask<16;mask++) {
    flags=(uint64_t)mask<<6;
    assert(kernel_roots_select(&roots,&spaces[1]));
    assert(kernel_roots_select(&roots,&spaces[0]));
    assert(kernel_roots_select(&roots,&spaces[2]));
    assert(kernel_roots_select(&roots,&spaces[0]));
    assert(!locked && ttbr1==spaces[3].root_physical);
  }
  unsigned int previous=writes;
  mmu_address_space_t foreign=spaces[1];
  assert(!kernel_roots_select(&roots,&foreign));
  ttbr1 ^= 4096; assert(!kernel_roots_select(&roots,&spaces[1])); ttbr1 ^= 4096;
  tcr ^= 1; assert(!kernel_roots_select(&roots,&spaces[1])); tcr ^= 1;
  vbar=0x90800; assert(!kernel_roots_select(&roots,&spaces[1]));
  assert(writes==previous && !locked && roots.active==&spaces[0]);
  setup(); corrupt_write=true;
  if (!setjmp(fatal)) {
    (void)kernel_roots_select(&roots,&spaces[1]);
    assert(!"post-write architectural change returned");
  }
  assert(locked);
  puts("Final upper/user-only mappings and TTBR0 ownership: PASS");
  return 0;
}
