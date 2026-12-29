#include "kernel_roots.h"
#include "kernel_status.h"
// Host aliases for a real page allocator's isolated fixture RAM bank.
#define FACTORY_RAM_START 0x310000ULL
#define FACTORY_RAM_PAGES 64U
static unsigned char factory_ram[FACTORY_RAM_PAGES*4096]
    __attribute__((aligned(4096)));
static kernel_roots_t native_roots;
bool native_factory_pointer(const void *p, size_t n, paddr_t *pa) {
  return address(p,n,factory_ram,sizeof(factory_ram),FACTORY_RAM_START,pa);
}
void *kernel_ram_pointer(paddr_t pa, size_t n) {
  if (pa < FACTORY_RAM_START || pa-FACTORY_RAM_START >= sizeof(factory_ram) ||
      n > sizeof(factory_ram)-(pa-FACTORY_RAM_START)) return NULL;
  return factory_ram+(pa-FACTORY_RAM_START);
}
kernel_roots_t *kernel_roots_current(void) { return &native_roots; }
void native_factory_registry_init(void) {
  idle.state=MMU_SPACE_ACTIVE;
  native_roots=(kernel_roots_t){.active=&idle,.count=1,.spaces={&idle}};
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
  current_root=root;
}
void kernel_root_fatal(void) {abort();}

const mmu_address_space_t *native_selected_space(void) {
  for (unsigned int n=0;n<native_roots.count;n++)
    if (native_roots.spaces[n]->root_physical==current_root)
      return native_roots.spaces[n];
  return current_root==idle.root_physical ? &idle : NULL;
}

bool kernel_ram_address(paddr_t pa,uint64_t n,vaddr_t *va) {
  if(!va || !n || pa>=KERNEL_RAM_LIMIT || n>KERNEL_RAM_LIMIT-pa ||
      (pa<0x100000000ULL && pa+n>0xfc000000ULL))return false;
  *va=KERNEL_BASE+pa;return true;
}
