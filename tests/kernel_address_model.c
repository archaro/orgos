// Native EL0 fixtures model their low synthetic symbols as CPU backing.
// Numeric conversion tests link the real kernel_address.c separately.
#include "kernel_address.h"
void *kernel_ram_pointer(paddr_t pa, size_t size) {
  (void)size; return (void *)(uintptr_t)pa;
}
bool kernel_pointer_physical(const void *p, size_t size, paddr_t *pa) {
  if (!p || !size || !pa) return false;
  *pa = (uintptr_t)p; return true;
}
