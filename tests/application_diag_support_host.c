// SPDX-License-Identifier: MIT
// All supported executable pages must participate in the immutable oracle.
#define FIXTURE_TEXT_END (FIXTURE_TEXT_BYTES - 4)
#define FIXTURE_CONSTANT_BYTES 4096
#include "context_fixture.h"
#include "../src/application_diag_support.h"

void console_printf(const char *format, ...) { (void)format; }
void mmu_get_info(mmu_info_t *info) {
  *info = (mmu_info_t){.ttbr0 = current_root};
}

int main(void) {
  for (unsigned int page = 0; page < sizeof(code) / 4096; page++) {
    app_diag_begin("snapshot fixture");
    app_diag_execution_snapshot(0);
    code[page * 4096 + 17] ^= 1;
    app_diag_execution_preserved(0);
    assert(app_diag.failures == 1);
    code[page * 4096 + 17] ^= 1;
  }
  app_diag_begin("snapshot fixture");
  app_diag_execution_snapshot(0);
  app_diag_execution_preserved(0);
  assert(!app_diag.failures);
  printf("PASS: immutable snapshot detects mutation in all %zu mapped text pages\n",
      sizeof(code) / 4096);
  return 0;
}
