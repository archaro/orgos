#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/fdt.c"
#include "../src/physmem.c"
__asm__(".global __image_phys_start,__image_phys_end\n"
        ".set __image_phys_start,0x80000\n"
        ".set __image_phys_end,0x1ce000\n");
static uint8_t firmware[512];
#define FW_PA 0x100000U
#define COPY_PA 0x180000U
void *kernel_ram_pointer(paddr_t pa,size_t size) {
  if (pa>=FW_PA && pa-FW_PA+size<=sizeof(firmware))
    return firmware+(pa-FW_PA);
  if (pa>=COPY_PA && pa-COPY_PA+size<=sizeof(fdt_storage))
    return fdt_storage+(pa-COPY_PA);
  assert(!"unexpected physical FDT access"); return NULL;
}
bool kernel_pointer_physical(const void *p,size_t size,paddr_t *pa) {
  assert(p==fdt_storage && size==sizeof(fdt_storage)); *pa=COPY_PA; return true;
}
static void word(unsigned int offset,uint32_t n) {
  firmware[offset]=n>>24; firmware[offset+1]=n>>16;
  firmware[offset+2]=n>>8; firmware[offset+3]=n;
}
static unsigned int cursor;
static void token(uint32_t n) { word(cursor,n); cursor+=4; }
static void property(uint32_t name,const void *data,unsigned int len) {
  token(3); token(len); token(name);
  memcpy(firmware+cursor,data,len); cursor=(cursor+len+3)&~3U;
}
int main(void) {
  firmware_fdt_address=0xfc000000ULL-8;
  assert(!fdt_init());
  firmware_fdt_address=FW_PA+1;
  assert(!fdt_init());
  firmware_fdt_address=0;
  assert(!fdt_init());
  const char names[]="#address-cells\0#size-cells\0device_type\0reg\0";
  cursor=56; token(1); token(0);
  uint8_t two[]={0,0,0,2}, one[]={0,0,0,1};
  property(0,two,4); property(15,one,4);
  token(1); memcpy(firmware+cursor,"memory@0",9); cursor+=12;
  property(27,"memory",7);
  uint8_t reg[]={0,0,0,0,0,0,0,0,8,0,0,0};
  property(39,reg,12); token(2); token(2); token(9);
  unsigned int strings=cursor;
  memcpy(firmware+strings,names,sizeof(names));
  unsigned int total=strings+sizeof(names);
  word(0,0xd00dfeed); word(4,total); word(8,56); word(12,strings);
  word(16,40); word(20,17); word(24,16); word(32,sizeof(names));
  word(36,strings-56);
  firmware_fdt_address=FW_PA;
  assert(fdt_init() && fdt_relocate());
  fdt_info_t info; assert(fdt_get_info(&info));
  assert(info.address==COPY_PA && fdt_original_address()==FW_PA);
  assert(!memcmp(firmware,fdt_storage,total));
  memset(firmware,0,sizeof(firmware)); // Parsing must use the private CPU alias.
  fdt_memory_map_t map;
  assert(fdt_get_memory_map(&map));
  assert(map.bank_count==1 && map.banks[0].address==0 && map.banks[0].size==0x8000000);
  assert(physmem_init());
  const physmem_map_t *physical=physmem_get_map();
  assert(physical && physical->reservation_count==3);
  assert(physical->reservations[0].kind==PHYSMEM_RESERVED_KERNEL &&
         physical->reservations[0].address==0x80000 &&
         physical->reservations[0].size==0x14e000);
  assert(physical->reservations[1].address==FW_PA);
  puts("FDT CPU aliases and complete physical image reservations: PASS");
}
