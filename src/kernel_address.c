#include "kernel_address.h"

static bool extent(uint64_t address, uint64_t size, uint64_t first,
                     uint64_t limit) {
  return size && address >= first && address < limit && size <= limit-address;
}
bool kernel_ram_address(paddr_t pa, uint64_t size, vaddr_t *va) {
  if (!va || !extent(pa, size, 0, KERNEL_RAM_LIMIT) ||
      (pa < 0x100000000ULL && pa+size > 0xfc000000ULL)) return false;
  *va = KERNEL_BASE + pa;
  return true;
}
bool kernel_device_address(paddr_t pa, uint64_t size, vaddr_t *va) {
  if (!va || !(extent(pa, size, 0xfc000000ULL, 0x100000000ULL) ||
               extent(pa, size, 0x600000000ULL, 0x604000000ULL))) return false;
  *va = KERNEL_BASE + pa;
  return true;
}
bool kernel_physical_address(vaddr_t va, uint64_t size, paddr_t *pa) {
  if (!pa || va < KERNEL_BASE) return false;
  uint64_t candidate = va-KERNEL_BASE;
  vaddr_t checked;
  if (!kernel_ram_address(candidate, size, &checked) || checked != va)
    return false;
  *pa = candidate;
  return true;
}
void *kernel_ram_pointer(paddr_t pa, size_t size) {
  vaddr_t va;
  return kernel_ram_address(pa, size, &va) ? (void *)(uintptr_t)va : NULL;
}
void *kernel_device_pointer(paddr_t pa, size_t size) {
  vaddr_t va;
  return kernel_device_address(pa, size, &va) ? (void *)(uintptr_t)va : NULL;
}
bool kernel_pointer_physical(const void *pointer, size_t size, paddr_t *pa) {
  return kernel_physical_address((uintptr_t)pointer, size, pa);
}
