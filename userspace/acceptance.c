#include "acceptance.h"

const unsigned long acceptance_constants[] = {6, 7};
volatile unsigned long acceptance_initialised = 5;
volatile unsigned long acceptance_zero;

// Volatile reads preserve real constant/data accesses at -O2. noipa keeps
// a genuine call and prevents interprocedural replacement of the body.
__attribute__((noipa)) static unsigned long multiply(unsigned long value) {
  volatile unsigned long local = value;
  const volatile unsigned long *constants = acceptance_constants;
  return local * constants[1];
}

unsigned long acceptance_run(void) {
  const volatile unsigned long *constants = acceptance_constants;
  volatile unsigned long local = constants[0];
  unsigned long result = multiply(local);
  acceptance_zero = acceptance_zero + result + acceptance_initialised;
  acceptance_initialised++;
  return acceptance_zero;
}
