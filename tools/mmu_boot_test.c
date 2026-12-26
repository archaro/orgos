#include "process_reference_test.h"
// Actual MMU boot sequence. Only architectural registers, AT responses,
// bootstrap storage and CPU-pointer/PA correspondence are modeled.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define __text_start boot_test_text_start
#define __text_end boot_test_text_end
#define __rodata_start boot_test_rodata_start
#define __rodata_end boot_test_rodata_end
#define __data_start boot_test_data_start
#define __data_end boot_test_data_end
#define __bss_start boot_test_bss_start
#define __bss_end boot_test_bss_end
#define __stack_bottom boot_test_stack_bottom
#define __stack_top boot_test_stack_top
#define exception_vectors boot_test_vectors
#include "../src/mmu.c"

extern const void *native_user_table_storage(unsigned int slot);
static uint64_t bootstrap_l2[512] __attribute__((aligned(4096)));
static uint64_t bootstrap_l3[KERNEL_IMAGE_L3_CAPACITY][512]
    __attribute__((aligned(4096)));
static mmu_info_t hardware={.id_aa64mmfr0=1,.sctlr=0x81005,
    .tcr=MMU_TCR_DUAL_4K,.mair=MMU_MAIR_DEVICE_NC_WB,
    .ttbr0=0x210000,.ttbr1=0x30000};
static uint64_t daif;
static unsigned int upper_switches, lower_switches, registration_audits;
static bool empty_registry;

static bool host_range(const void *p,size_t n,const void *base,size_t size,
    paddr_t first,paddr_t *pa) {
  uintptr_t a=(uintptr_t)p,b=(uintptr_t)base;
  if(!n || a<b || a-b>=size || n>size-(a-b))return false;
  *pa=first+a-b;return true;
}
bool __real_kernel_pointer_physical(const void *,size_t,paddr_t *);
bool __wrap_kernel_pointer_physical(const void *p,size_t n,paddr_t *pa) {
  if((uintptr_t)p>=KERNEL_BASE)
    return __real_kernel_pointer_physical(p,n,pa);
  return host_range(p,n,upper_pages,sizeof(upper_pages),0x220000,pa) ||
      host_range(p,n,kernel_idle_root,sizeof(kernel_idle_root),0x210000,pa) ||
      host_range(p,n,native_user_table_storage(0),
          2*KERNEL_USER_TABLES*MMU_PAGE_SIZE,0x200000,pa) ||
      host_range(p,n,__application_storage_start,(uintptr_t)__application_storage_end-(uintptr_t)__application_storage_start+1,
          0x100000,pa) ||
      host_range(p,n,__app_data0_start,EL0_APP_DATA_BYTES+1,0x2fe000,pa) ||
      host_range(p,n,__app_data1_start,EL0_APP_DATA_BYTES+1,0x302000,pa) ||
      host_range(p,n,__el0_stack_bottom,4097,0x2fc000,pa) ||
      host_range(p,n,__el0_stack1_bottom,4097,0x2fd000,pa);
}
void *__wrap_kernel_ram_pointer(paddr_t pa,size_t n) {
  if(pa==0x10000 && n<=sizeof(bootstrap_l2))return bootstrap_l2;
  if(pa>=0x20000 && pa-0x20000<sizeof(bootstrap_l3) &&
      n<=sizeof(bootstrap_l3)-(pa-0x20000))
    return (unsigned char *)bootstrap_l3+(pa-0x20000);
  return NULL;
}
uint64_t mmu_arch_lock(void) {uint64_t f=daif;daif=0x3c0;return f;}
void mmu_arch_unlock(uint64_t flags) {daif=flags;}
void mmu_arch_info(mmu_info_t *i) {if(i)*i=hardware;}
bool mmu_arch_enabled(void) {return hardware.sctlr&1;}
uint64_t mmu_arch_features(void) {return hardware.id_aa64mmfr0;}
paddr_t mmu_arch_root(void) {return hardware.ttbr0;}
void mmu_arch_context(uint64_t *sp,uint64_t *pc,uint64_t *el,
    uint64_t *sel,uint64_t *vbar) {
  *sp=(uintptr_t)__stack_top;*pc=(uintptr_t)__text_start;
  *el=4;*sel=1;*vbar=(uintptr_t)exception_vectors;
}
void mmu_arch_replace(uint64_t value,bool high) {
  assert(daif==0x3c0);
  if(high) {
    // Publication cannot happen before the registry and all hierarchies
    // have passed the real bootstrap structural checks.
    assert(!ready && !kernel_roots_current() &&
        roots.count==KERNEL_PERMANENT_ROOTS && roots.active==&idle &&
        kernel_roots_users_valid(&roots,true));
    hardware.ttbr1=value;upper_switches++;
  } else {hardware.ttbr0=value;lower_switches++;}
}
uint64_t mmu_arch_translate(uint64_t va,bool write,bool user) {
  mmu_descriptor_info_t i;
  const mmu_address_space_t *space=va>=KERNEL_BASE ? &upper : roots.active;
  if(!space || !mmu_space_inspect(space,va,&i))return 1|(5ULL<<1);
  bool deny=i.kind==MMU_DESC_UNMAPPED ||
      (user && !(i.access_permissions&1)) ||
      (write && (i.access_permissions&2));
  if(deny)return 1|((uint64_t)(i.kind==MMU_DESC_UNMAPPED ?
      4+i.level : 12+i.level)<<1);
  return i.physical_address&~4095ULL;
}
bool __real_kernel_roots_users_valid(const kernel_roots_t *,bool);
bool __wrap_kernel_roots_users_valid(const kernel_roots_t *r,bool full) {
  registration_audits++;
  if(empty_registry && registration_audits==1)roots.count=0;
  return __real_kernel_roots_users_valid(r,full);
}
uint64_t timer_now_us(void) {return 0;}
// This boot-only fixture has no admitted process. Process fixtures link the
// real context owner, factory and selector instead of this empty observation.
const user_space_t *el0_context_execution_space(process_ref_t process,
    user_space_ref_t *owner) {
  (void)process;(void)owner;return NULL;
}
static bool same(const char *a,const char *b) {
  while(*a && *a==*b) {a++;b++;}
  return *a==*b;
}
void exception_panic(uint64_t vector,uint64_t esr,uint64_t pc,
    uint64_t far,uint64_t spsr) {
  fprintf(stderr,"Unexpected MMU boot panic: %llu %llx %llx %llx %llx\n",
      (unsigned long long)vector,(unsigned long long)esr,(unsigned long long)pc,
      (unsigned long long)far,(unsigned long long)spsr);abort();
}
int main(int argc,char **argv) {
  unsigned int blocks=(uintptr_t)__image_protected_blocks;
  for(unsigned int n=0;n<KERNEL_IMAGE_L3_CAPACITY;n++)
    bootstrap_l2[n]=n<blocks ? (0x20000+n*4096)|3U :
        n*MMU_BLOCK_SIZE|UINT64_C(0x0060000000000709);
  bool bad_idle=argc>1 && same(argv[1],"bad-idle");
  bool bad_boot=argc>1 && same(argv[1],"bad-bootstrap");
  empty_registry=argc>1 && same(argv[1],"empty-registry");
  if(bad_idle)kernel_idle_root[1]=3;
  if(bad_boot)bootstrap_l3[blocks][0]=3;
  physmem_map_t memory={.bank_count=4,
    .banks={{0,0x3b300000},{0x40000000,0xbc000000},
      {0x100000000ULL,0x80000000},{0x180000000ULL,0x80000000}}};
  for(unsigned int n=0;n<memory.bank_count;n++)
    memory.described_ram_bytes+=memory.banks[n].size;
  bool ok=mmu_init(&memory);
  if(bad_idle || bad_boot || empty_registry) {
    assert(!ok && !ready && !upper_switches && !lower_switches && !daif &&
        hardware.ttbr1==0x30000 && !mmu_high_address_space() &&
        !kernel_roots_current());
    assert(same(mmu_init_error(),bad_boot ?
        "MMU bootstrap or table backing registration" :
        "MMU structural mapping validation"));
    puts("MMU boot: malformed bootstrap/idle/registry rejects before publication PASS");
    return 0;
  }
  if(!ok) {fprintf(stderr,"MMU boot failed: %s\n",mmu_init_error());return 1;}
  assert(upper_switches==1 && !lower_switches && !daif && registration_audits &&
      roots.count==KERNEL_PERMANENT_ROOTS && kernel_roots_current()==&roots && mmu_kernel_valid());
#if ORGOS_DEVELOPMENT
  assert(mmu_activate_address_space(user_space_static(0)->space));
  assert(mmu_current_root()==user_space_static(0)->space->root_physical);
  assert(mmu_restore_kernel_space() && lower_switches==2 && mmu_kernel_valid());
#else
  assert(mmu_restore_kernel_space() && !lower_switches && mmu_kernel_valid());
#endif
  puts("MMU boot: actual initialization, 8 GiB RAM map, registry audit and static selection PASS");
}
