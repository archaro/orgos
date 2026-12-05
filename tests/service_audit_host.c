// SPDX-License-Identifier: MIT
#define TEST_REAL_IPC
#define TEST_EXIT
#include "context_fixture.h"
#include "../src/ipc_abi.h"
void console_printf(const char *format, ...) { (void)format; }

int main(void) {
  custom_call = true;
  next_call = (el0_syscall_request_t){.operation = SYSCALL_NOP};
  assert(el0_context_start_application(0));
  assert(el0_context_resume(0));
  fixture_full_audits = fixture_live_checks = 0;
  assert(syscall_service(0));
  assert(fixture_full_audits == 2 && fixture_live_checks > 0);
  assert(!servicing && contexts[0].info.state == EL0_CONTEXT_YIELDED);

  // No audit result survives a claim. Admission must reject bad topology.
  assert(el0_context_resume(0));
  fixture_topology_valid = false;
  el0_syscall_request_t call;
  assert(!el0_context_syscall_begin(0, &call) && !servicing);
  fixture_topology_valid = true;
  assert(el0_context_syscall_begin(0, &call));
  fixture_live_valid = false;
  unsigned char byte;
  assert(!el0_context_syscall_owned(0));
  assert(!user_memory_copy_from(0, &byte, EL0_APP_DATA_VA, 1));
  assert(!el0_context_syscall_complete(0, 0, 0));
  fixture_live_valid = true;

  // Corruption after admission must fail the final full topology audit,
  // retain the request/claim, and never manufacture a completed result.
  fixture_topology_valid = false;
  assert(!el0_context_syscall_complete(0, 0, 0));
  assert(contexts[0].info.state == EL0_CONTEXT_SYSCALL && servicing);
  fixture_topology_valid = true;
  assert(el0_context_syscall_complete(0, 0, 0));
  assert(el0_context_reset(0));

  next_call.operation = SYSCALL_EXIT;
  assert(el0_context_start_application(0) && el0_context_resume(0));
  assert(el0_context_syscall_begin(0, &call));
  fixture_topology_valid = false;
  assert(!el0_context_syscall_exit(0, -23));
  assert(contexts[0].info.completion_reason == EL0_COMPLETION_NONE && servicing);
  fixture_topology_valid = true;
  assert(el0_context_syscall_exit(0, -23));
  assert(!servicing && contexts[0].info.exit_status == -23);
  assert(el0_context_reset(0));
  next_call = (el0_syscall_request_t){.operation = SYSCALL_IPC_CALL,
      .arguments = {IPC_ENDPOINT_ECHO, IPC_ECHO, EL0_APP_RODATA_VA, 16,
                    EL0_APP_DATA_VA + 64, 16}};
  assert(el0_context_start_application(0) && el0_context_resume(0));
  fixture_full_audits = fixture_live_checks = 0;
  assert(syscall_service(0));
  assert(fixture_full_audits == 2 && fixture_live_checks > 0);
  assert(!memcmp(data_pages[0] + 64, immutable, 16));
  assert(!servicing);
  puts("PASS: claim-scoped live checks, two full audits, fresh admission, "
       "live/copy rejection and full topology checks before return and EXIT");
  return 0;
}
