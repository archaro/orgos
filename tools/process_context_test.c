// Native-only inclusion permits counter-boundary testing without a firmware
// counter setter, diagnostic hook or alternate context implementation.
#include <assert.h>
#include <stdio.h>
#include "../src/el0_context.c"

void process_identity_exhaustion_test(void) {
  assert(el0_context_empty(0) && el0_context_empty(1));
  last_instance = UINT64_MAX - 1;
  process_ref_t final, untouched = {9, 11};
  assert(el0_context_start_application((process_ref_t){0, 0}, &final));
  assert(final.instance == UINT64_MAX);
  el0_context_info_t before = contexts[0].info;
  assert(!el0_context_start_application((process_ref_t){1, 0}, &untouched));
  assert(untouched.slot == 9 && untouched.instance == 11);
  assert(last_instance == UINT64_MAX && el0_context_empty(1));
  assert(!memcmp(&before, &contexts[0].info, sizeof(before)));
  assert(el0_context_terminate(final));
  assert(!el0_context_start_application(final, &untouched));
  assert(el0_context_associated(final) && !el0_context_live(final));
  assert(el0_context_reset(final));
  assert(!el0_context_start_application((process_ref_t){0, 0}, &untouched));
  assert(el0_context_empty(0) && el0_context_empty(1));
  assert(last_instance == UINT64_MAX);
  puts("Exact process references: non-repeating identity exhaustion PASS");
}

#ifdef RUNTIME_FACTORY_TEST
uint64_t native_process_sequence(void) { return last_instance; }
void native_attachment_guard(const user_space_t *space, bool attached) {
  assert(!active && !kernel_return && !servicing);
  assert(contexts[0].info.lifetime == EL0_INSTANCE_TERMINATED);
  contexts[0].space = attached ? space : mmu_context_user_space(0);
}
#endif
