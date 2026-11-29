#include "kernel_roots.h"

bool kernel_roots_valid(const kernel_roots_t *roots) {
  if (!roots || !roots->active)
    return false;
  bool active_owned = false;
  for (unsigned int i = 0; i < 3; i++) {
    const mmu_address_space_t *space = roots->spaces[i];
    if (!space || space->state != (space == roots->active ?
        MMU_SPACE_ACTIVE : MMU_SPACE_SEALED))
      return false;
    active_owned |= space == roots->active;
    for (unsigned int j = 0; j < i; j++)
      if (space == roots->spaces[j] ||
          space->root_physical == roots->spaces[j]->root_physical)
        return false;
  }
  return active_owned;
}

bool kernel_roots_select(kernel_roots_t *roots,
                         const mmu_address_space_t *target) {
  if (!roots || !target)
    return false;
  bool admitted = false;
  for (unsigned int i = 0; i < 3; i++)
    admitted |= roots->spaces[i] == target;
  if (!admitted)
    return false;
  uint64_t flags = kernel_root_lock();
  if (!kernel_roots_valid(roots) ||
      !kernel_root_hw_valid(roots->active->root_physical)) {
    kernel_root_unlock(flags);
    return false;
  }
  if (target != roots->active) {
    kernel_root_write(target->root_physical);
    roots->active->state = MMU_SPACE_SEALED;
    roots->active = (mmu_address_space_t *)target;
    roots->active->state = MMU_SPACE_ACTIVE;
    if (!kernel_root_hw_valid(target->root_physical))
      kernel_root_fatal();
  }
  kernel_root_unlock(flags);
  return true;
}
