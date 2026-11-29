#include "kernel_status.h"
#include "kernel_address.h"

static const uint64_t operands[] = {6, 7};
static volatile uint64_t answer;

// Keep real nested C calls and volatile stack/data accesses in the image.
// Each observation executes in its caller, rather than in a shared stub.
__attribute__((noipa)) static uint64_t leaf(
    kernel_observation_t o[3], uint64_t a) {
  volatile uint64_t local = a * *(const volatile uint64_t *)&operands[1];
  kernel_observe(&o[2]);
  return local;
}

__attribute__((noipa)) static uint64_t middle(
    kernel_observation_t o[3], uint64_t a) {
  volatile uint64_t local = a;
  kernel_observe(&o[1]);
  return leaf(o, local);
}

bool kernel_execution_probe(kernel_observation_t o[3], uint64_t *result) {
  if (!o || !result)
    return false;
  volatile uint64_t local = *(const volatile uint64_t *)&operands[0];
  kernel_observe(&o[0]);
  answer = middle(o, local);
  *result = answer;
  bool pass = answer == 42 && mmu_kernel_valid();
  for (unsigned int i = 0; i < 3; i++) {
    paddr_t pa;
    mmu_translation_t t;
    pass &= kernel_physical_address(o[i].pc, 4, &pa) &&
        mmu_translate(o[i].pc, &t) && !t.fault && t.physical_address == pa &&
        kernel_physical_address(o[i].sp-16, 16, &pa) &&
        mmu_translate_write(o[i].sp-16, &t) && !t.fault &&
        t.physical_address == pa;
  }
  return pass;
}
