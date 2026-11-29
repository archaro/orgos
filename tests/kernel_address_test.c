#include <assert.h>
#include <stdio.h>
#include "kernel_address.h"
int main(void) {
  vaddr_t va=123; paddr_t pa=123;
  assert(kernel_ram_address(0x100000,4096,&va) && va==KERNEL_BASE+0x100000);
  assert(kernel_physical_address(va,4096,&pa) && pa==0x100000);
  assert(!kernel_physical_address(0x100000,4096,&pa) && pa==0x100000);
  assert(!kernel_physical_address(UINT64_MAX,2,&pa));
  assert(!kernel_ram_address(0xfbfff000,8192,&va));
  assert(!kernel_ram_address(0xfc000000,1,&va));
  assert(!kernel_ram_address(0x200000000ULL,1,&va));
  assert(!kernel_ram_address(UINT64_MAX,4096,&va));
  assert(!kernel_ram_address(0,0,&va));
  assert(kernel_ram_address(0x100000000ULL,4096,&va));
  assert(kernel_device_address(0xfd500000,4,&va) && va==KERNEL_BASE+0xfd500000);
  assert(!kernel_physical_address(va,4,&pa)); // Device VA is not a RAM pointer.
  assert(kernel_device_address(0x600000000ULL,4,&va));
  assert(!kernel_device_address(0x604000000ULL,4,&va));
  assert(!kernel_device_address(0x100000,4,&va));
  assert(!kernel_device_address(0xffffffff,4,&va));
  puts("Checked RAM/Device address conversions and rejection: PASS");
}
