#include "kernel_roots.h"
#include "kernel_status.h"
// Host aliases for a real page allocator's isolated fixture RAM bank.
#define FACTORY_RAM_START 0x310000ULL
#define FACTORY_RAM_PAGES 64U
static unsigned char factory_ram[FACTORY_RAM_PAGES*4096]
    __attribute__((aligned(4096)));
static kernel_roots_t native_roots;
static paddr_t factory_ram_base=FACTORY_RAM_START;
void native_factory_ram_base(paddr_t base) {factory_ram_base=base;}
uint64_t native_invalidations;
unsigned int native_bad_alias;
static unsigned int alias_calls;
bool native_factory_pointer(const void *p, size_t n, paddr_t *pa) {
  return address(p,n,factory_ram,sizeof(factory_ram),factory_ram_base,pa);
}
void *kernel_ram_pointer(paddr_t pa, size_t n) {
  if (pa < factory_ram_base || pa-factory_ram_base >= sizeof(factory_ram) ||
      n > sizeof(factory_ram)-(pa-factory_ram_base)) return NULL;
  unsigned char *p=factory_ram+(pa-factory_ram_base);
  if (native_bad_alias && ++alias_calls==native_bad_alias) return p+4096;
  return p;
}
void native_alias_failure(unsigned int n) {native_bad_alias=n;alias_calls=0;}
kernel_roots_t *kernel_roots_current(void) { return &native_roots; }
void native_factory_registry_init(void) {
  idle.state=MMU_SPACE_ACTIVE;
  native_roots=(kernel_roots_t){.active=&idle,.count=KERNEL_PERMANENT_ROOTS,
      .spaces={&idle,
#if ORGOS_DEVELOPMENT
      users[0],users[1]
#endif
      },.owners={NULL,
#if ORGOS_DEVELOPMENT
      user_space_static(0),user_space_static(1)
#endif
      }};
}
bool native_registry_valid(void) {
  if (!native_roots.count) return current_root==idle.root_physical;
  return kernel_roots_valid(&native_roots) &&
      current_root==native_roots.active->root_physical &&
      kernel_roots_users_valid(&native_roots,true);
}
uint64_t kernel_root_lock(void) {return kernel_irq_lock();}
void kernel_root_unlock(uint64_t f) {kernel_irq_unlock(f);}
bool kernel_root_hw_valid(paddr_t expected) {
  return current_root==expected && mmu_kernel_valid();
}
void kernel_root_write(paddr_t root) {
  current_root=root;native_invalidations++;
}
void kernel_root_fatal(void) {abort();}

const mmu_address_space_t *native_selected_space(void) {
  for (unsigned int n=0;n<native_roots.count;n++)
    if (native_roots.spaces[n]->root_physical==current_root)
      return native_roots.spaces[n];
  for(unsigned int n=0;n<2;n++)
    if(users[n] && users[n]->root_physical==current_root)return users[n];
  return &idle;
}

bool kernel_ram_address(paddr_t pa,uint64_t n,vaddr_t *va) {
  if(!va || !n || pa>=KERNEL_RAM_LIMIT || n>KERNEL_RAM_LIMIT-pa ||
      (pa<0x100000000ULL && pa+n>0xfc000000ULL))return false;
  *va=KERNEL_BASE+pa;return true;
}
