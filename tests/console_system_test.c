#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "kernel_address.h"

// Call the production handlers. Unused command sections are discarded;
// retained formatting and address conversion use the real implementations.
#include "../src/console.c"
#include "../src/console_system.c"

static char output[16384];
static unsigned int used, mailbox_calls;
static bool available=true;
static physmem_map_t inventory={.bank_count=1,.banks={{0,0x8000000}},
  .reservation_count=1,.reservations={{0x80000,0x14e000,
                                     PHYSMEM_RESERVED_KERNEL}}};
void uart_putc(char c) {
  assert(used+1<sizeof(output));
  if (c!='\r') output[used++]=c;
}
bool mailbox_get_board_revision(uint32_t *revision) {
  mailbox_calls++; *revision=0xa03111; return true;
}
bool mailbox_get_clock_rate(uint32_t clock,uint32_t *hz) {
  assert(clock==MAILBOX_CLOCK_UART); mailbox_calls++; *hz=48000000;
  return true;
}
bool mailbox_get_arm_memory(uint32_t *base,uint32_t *size) {
  mailbox_calls++; *base=0; *size=0x3c000000; return true;
}
uint64_t mmu_ram_mapped_bytes(void) { return 0x20000000; }
bool fdt_get_info(fdt_info_t *info) {
  *info=(fdt_info_t){.address=0x180000,.total_size=4096,.version=17};
  return available;
}
uint64_t fdt_original_address(void) { return 0x1000000; }
bool fdt_get_memory_map(fdt_memory_map_t *map) { (void)map; return false; }
bool fdt_get_pcie_dma(fdt_pcie_dma_t *dma) { (void)dma; return false; }
const physmem_map_t *physmem_get_map(void) {
  return available ? &inventory : NULL;
}
static void clear(void) { memset(output,0,sizeof(output)); used=0; }
int main(void) {
  cmd_memory("extra");
  assert(strstr(output,"Usage: memory") && mailbox_calls==0);
  clear(); cmd_memory("");
  assert(mailbox_calls==3);
  assert(strstr(output,"ARM low-memory allocation (firmware):"));
  assert(strstr(output,"TTBR1 RAM (all banks): 512 MiB"));
  assert(!strstr(output,"partial final RAM block"));
  clear(); cmd_fdt("");
  assert(strstr(output,"Firmware PA      : 0x0000000001000000"));
  assert(strstr(output,"OrgOS copy PA    : 0x0000000000180000"));
  assert(strstr(output,"OrgOS copy VA    : 0xFFFFFF8000180000"));
  clear(); cmd_physmem("");
  assert(strstr(output,"OrgOS kernel: 0x0000000000080000"));
  assert(strstr(output,"see page for allocator state"));
  assert(!strstr(output,"allocation not enabled"));
  available=false;
  clear(); cmd_physmem("");
  assert(strstr(output,"Physical memory map unavailable"));
  clear(); cmd_fdt("");
  assert(strstr(output,"Not available or invalid"));
  assert(!strstr(output,"OrgOS copy VA"));
  puts("Memory console syntax, address provenance and allocator labels: PASS");
  return 0;
}
