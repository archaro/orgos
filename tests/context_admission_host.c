// Synthetic admission assertions using the common hardware/backing fixture.
#include "context_fixture.h"

int main(void) {
  for (unsigned int id = 0; id < 2; id++) {
    memset(stacks, 0xa5, sizeof(stacks));
    memset(data_pages, 0x5a, sizeof(data_pages));
    fixture_capture();
    assert(!el0_context_start_application(2));
    assert(!el0_context_start_application(UINT32_MAX));
    fixture_unchanged();
    environment = false;
    assert(!el0_context_start_application(id));
    environment = true;
    fixture_unchanged();
    serial_active = true;
    assert(!el0_context_start_application(id));
    serial_active = false;
    fixture_unchanged();
    current_root = spaces[id].root_physical;
    assert(!el0_context_start_application(id));
    current_root = idle_space.root_physical;
    fixture_unchanged();
    image_valid = false;
    assert(!el0_context_start_application(id));
    image_valid = true;
    fixture_unchanged();
    bad_backing = true;
    assert(!el0_context_start_application(id));
    bad_backing = false;
    fixture_unchanged();
    active = &contexts[id];
    assert(!el0_context_start_application(id));
    active = NULL;
    fixture_unchanged();
    exception_frame_t continuation = {0};
    kernel_return = &continuation;
    assert(!el0_context_start_application(id));
    kernel_return = NULL;
    fixture_unchanged();
    bool *invalid[] = {&bad_pa, &bad_uxn, &bad_pxn, &bad_ap};
    for (unsigned int n = 0; n < 4; n++) {
      *invalid[n] = true;
      assert(!el0_context_start_application(id));
      *invalid[n] = false;
      fixture_unchanged();
    }
    exception_frame_t diagnostic = {.elr = application_image.entry,
        .sp = EL0_STACK_TOP, .sp_el0 = EL0_STACK_TOP};
    assert(!el0_context_start(id, &diagnostic));
    assert(!el0_context_start(id, NULL));
    fixture_unchanged();
    uint64_t counter = last_instance;
    last_instance = UINT64_MAX;
    fixture_capture();
    assert(!el0_context_start_application(id));
    fixture_unchanged();
    last_instance = counter;
    assert(el0_context_start_application(id));
    fixture_initialised(id);
    assert(contexts[id].info.instance == counter + 1);
    fixture_capture();
    assert(!el0_context_start_application(id));
    assert(!el0_context_start(id, &diagnostic));
    fixture_unchanged();
    contexts[id].image = NULL;
    fixture_capture();
    assert(!el0_context_user_memory_ready(id));
    assert(!el0_context_resume(id));
    fixture_unchanged();
    contexts[id].image = &application_image;
    paddr_t owned_data = contexts[id].info.physical_data;
    contexts[id].info.physical_data++;
    fixture_capture();
    assert(!el0_context_user_memory_ready(id));
    assert(!el0_context_resume(id));
    fixture_unchanged();
    contexts[id].info.physical_data = owned_data;
    unsigned char byte;
    assert(user_memory_copy_from(id, &byte, EL0_STACK_VA, 1) && byte == 0);
    assert(user_memory_validate(id, EL0_APP_DATA_VA, 1, USER_MEMORY_READ));
    assert(syscall_resume(id));
    assert(contexts[id].info.state == EL0_CONTEXT_YIELDED);
    assert(!contexts[id].saved.x[0] && !contexts[id].saved.x[1]);
    assert(contexts[id].image == &application_image);
    assert(el0_context_reset(id));
    assert(contexts[id].info.workload == EL0_WORKLOAD_NONE);
    assert(!contexts[id].image);
    assert(el0_context_start_application(id));
    assert(el0_context_resume(id));
    el0_syscall_request_t request;
    assert(el0_context_syscall_begin(id, &request));
    fixture_capture();
    assert(!el0_context_start_application(id));
    assert(!el0_context_start_application(1 - id));
    assert(!el0_context_reset(id));
    fixture_unchanged();
    assert(el0_context_syscall_complete(id, 0, 0));
    assert(el0_context_reset(id));
    // Synthetic cross-region branch/trap: identical legacy PC and ESR,
    // actual production exception handler, different admission identities.
    assert(el0_context_start_application(id));
    trap_esr = 0x56000040;
    trap_pc = (uintptr_t)__el0_text_start + 4;
    assert(el0_context_resume(id));
    assert(contexts[id].info.state == EL0_CONTEXT_FAULTED);
    fixture_capture();
    assert(!el0_context_start_application(id));
    fixture_unchanged();
    assert(el0_context_reset(id));
    diagnostic.elr = (uintptr_t)__el0_text_start;
    assert(el0_context_start(id, &diagnostic));
    assert(el0_context_resume(id));
    assert(contexts[id].info.state == EL0_CONTEXT_YIELDED);
    assert(contexts[id].info.workload == EL0_WORKLOAD_DIAGNOSTIC);
    assert(!contexts[id].image);
    assert(el0_context_reset(id));
    assert(el0_context_start(id, &diagnostic));
    trap_esr = 0x56000041;
    assert(el0_context_resume(id));
    assert(contexts[id].info.state == EL0_CONTEXT_EXITED);
    uint64_t exited_instance = contexts[id].info.instance;
    assert(el0_context_start_application(id));
    fixture_initialised(id);
    assert(contexts[id].info.instance == exited_instance + 1);
    assert(el0_context_reset(id));
    trap_esr = 0x56000000; trap_pc = 0;
    // Old frame aliases survive the commit-time scrub through a local copy.
    memcpy(stacks[id], &diagnostic, sizeof(diagnostic));
    assert(el0_context_start(id, (exception_frame_t *)stacks[id]));
    assert(!memcmp(&contexts[id].saved, &diagnostic, sizeof(diagnostic)));
    assert(el0_context_reset(id));
  }
  paddr_t pa;
  assert(kernel_user_instruction_valid(&spaces[0], EL0_APP_TEXT_VA, &pa));
  assert(!kernel_user_instruction_valid(&spaces[0],
      EL0_APP_TEXT_VA + 64, &pa));
  assert(!kernel_user_instruction_valid(&spaces[0],
      EL0_APP_TEXT_TOP - 4, &pa));
  assert(!kernel_user_instruction_valid(&spaces[0], EL0_APP_TEXT_VA + 1, &pa));
  printf("PASS: %u transactional checks; both IDs, synthetic traps/dispatch, "
         "workload policy, ownership, padding and reuse\n", fixture_checks);
  return 0;
}
