#include "mmu.h"
#include "kernel_roots.h"
#include "el0_context.h"
#include "process_space.h"
#include "foreground_timing.h"

bool mmu_restore_kernel_space(void) {
  kernel_roots_t *r = kernel_roots_current();
  return r && kernel_roots_select_idle(r);
}
bool mmu_activate_borrowed_space(user_space_borrow_t borrow) {
  kernel_roots_t *r = kernel_roots_current();
  return r && kernel_roots_select_borrowed(r,borrow);
}
bool mmu_register_user_space(const user_space_t *space, uint64_t generation) {
  kernel_roots_t *r = kernel_roots_current();
  return r && el0_context_foreground_quiescent() &&
      kernel_roots_add(r, space, generation);
}
bool mmu_unregister_user_space(const user_space_t *space, uint64_t generation) {
  kernel_roots_t *r = kernel_roots_current();
  return r && el0_context_foreground_quiescent() &&
      (!el0_context_space_attached(space) ||
       user_space_process_retiring(space,generation)) &&
      kernel_roots_remove(r, space, generation);
}

bool mmu_activate_process_space(process_ref_t process) {
  foreground_timing_token_t timing=foreground_timing_begin();
  kernel_roots_t *r = kernel_roots_current();
  bool selected=r && kernel_roots_select_process(r,process);
  foreground_timing_end(FOREGROUND_ROOT,timing);
  return selected;
}
