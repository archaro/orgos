#include <assert.h>
#include <stdio.h>
#include "mmio.h"
#include "pcie_io.h"
static uint32_t registers[4];
static unsigned int accesses;
void *kernel_device_pointer(paddr_t pa,size_t size) {
  assert(pa>=0xfd500000 && pa+size<=0xfd500010);
  accesses++; return (uint8_t *)registers+(pa-0xfd500000);
}
int main(void) {
  mmio_write(0xfd500000,0x12345678);
  assert(mmio_read(0xfd500000)==0x12345678);
  pcie_write16(0xfd500006,0xabcd);
  assert(pcie_read16(0xfd500006)==0xabcd && accesses==4);
  puts("Word/halfword MMIO uses CPU Device aliases: PASS");
}
