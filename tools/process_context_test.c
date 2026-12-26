#include "process_reference_test.h"
// Native-only inclusion permits counter-boundary testing without a firmware
// counter setter, diagnostic hook or alternate context implementation.
#include <assert.h>
#include <stdio.h>
#include "../src/el0_context.c"

void process_identity_exhaustion_test(void) {
  assert(el0_context_empty(0) && el0_context_empty(1));
  last_instance = UINT64_MAX - 1;
  process_ref_t final, untouched = {9, 11};
  assert((el0_context_create_application(0,test_application(), &final) == PROCESS_OK));
  assert(final.instance == UINT64_MAX);
  el0_context_info_t before = contexts[0].info;
  assert(!(el0_context_create_application(1,test_application(), &untouched) == PROCESS_OK));
  assert(untouched.slot == 9 && untouched.instance == 11);
  assert(last_instance == UINT64_MAX && el0_context_empty(1));
  assert(!memcmp(&before, &contexts[0].info, sizeof(before)));
  assert(el0_context_terminate(final));
  assert(!(el0_context_create_application((final).slot,test_application(), &untouched) == PROCESS_OK));
  assert(el0_context_associated(final) && !el0_context_live(final));
  assert((el0_context_destroy(final) == PROCESS_OK));
  assert(!(el0_context_create_application(0,test_application(), &untouched) == PROCESS_OK));
  assert(el0_context_empty(0) && el0_context_empty(1));
  assert(last_instance == UINT64_MAX);
  puts("Exact process references: non-repeating identity exhaustion PASS");
}

#ifdef RUNTIME_FACTORY_TEST
uint64_t native_process_sequence(void) { return last_instance; }
user_space_ref_t native_process_space(unsigned int slot) {
  return contexts[slot].owner;
}
#endif
