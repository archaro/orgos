// Run the target's private application-buffer cases under the shared
// synthetic hardware fixture. No production interface is added.
#include <assert.h>
#include <stdio.h>
#include "../src/console_ipc.c"

void run_application_ipc_diagnostics(void) {
  assert(el0_diag_contexts_empty());
  checks = failures = cases_run = 0;
  mmu_get_info(&kernel_mmu);
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++)
    application_buffers(id);
  assert(reset());
  assert(failures == 0 && el0_diag_contexts_empty());
  printf("PASS: %u target application IPC-buffer cases, %u checks under "
         "synthetic hardware\n", cases_run, checks);
}
