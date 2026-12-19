// Exercise the production diagnostic sequence, including its private helpers.
// Execution/claim edges are modeled by system_information_test.c; controlled
// copying, staged transport and system handlers are production implementations.
#include <assert.h>
#include <stdio.h>
#include "../src/console_ipc.c"

void system_ipc_diagnostic_test(void) {
  checks = failures = cases_run = 0;
  mmu_get_info(&kernel_mmu);
  system_cases();
  printf("System IPC diagnostic sequence: %u cases, %u failures\n",
      cases_run, failures);
  fflush(stdout);
  assert(!failures);
}
