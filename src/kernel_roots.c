#include "kernel_roots.h"
#include "kernel_map.h"

bool kernel_roots_valid(const kernel_roots_t *roots) {
  if (!roots || !roots->active || roots->count < 3 ||
      roots->count > KERNEL_ROOT_CAPACITY || roots->owners[0] ||
      roots->generations[0] || roots->generations[1] || roots->generations[2] ||
      roots->owners[1] != user_space_static(0) ||
      roots->owners[2] != user_space_static(1))
    return false;
  bool active_owned = false;
  for (unsigned int i = 0; i < roots->count; i++) {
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
    const mmu_address_space_t *target, uint64_t generation, uint64_t borrow) {
  if (!roots || !target || roots->count < 3 ||
      roots->count > KERNEL_ROOT_CAPACITY)
    return false;
  bool admitted = false;
  for (unsigned int i = 0; i < roots->count; i++)
    if (roots->spaces[i] == target && roots->generations[i] == generation)
      admitted = !generation ||
          user_space_borrow_valid(target, generation, borrow);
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

bool kernel_roots_users_valid(const kernel_roots_t *roots, bool full) {
  if (!kernel_roots_valid(roots)) return false;
  for (unsigned int i = 1; i < roots->count; i++) {
    const user_space_t *d = roots->owners[i];
    if (!d || d->space != roots->spaces[i] ||
        !user_space_registration_valid(d, roots->generations[i]) ||
        d->space->tables != d->tables ||
        d->space->table_count != KERNEL_USER_TABLES ||
        d->space->root_physical != d->tables[0].physical ||
        (full && !kernel_user_valid(d))) return false;
  }
  return true;
}

bool kernel_roots_add(kernel_roots_t *roots, const user_space_t *d,
    uint64_t generation) {
  if (!roots || !d || !generation || roots->count >= KERNEL_ROOT_CAPACITY ||
      roots->active != roots->spaces[0] ||
      !user_space_registration_valid(d, generation) ||
      d->space->state != MMU_SPACE_SEALED || !kernel_user_valid(d))
    return false;
  for (unsigned int i = 0; i < roots->count; i++)
    if (roots->spaces[i] == d->space ||
        roots->spaces[i]->root_physical == d->space->root_physical)
      return false;
  uint64_t flags = kernel_root_lock();
  if (!kernel_roots_valid(roots) ||
      !kernel_root_hw_valid(roots->active->root_physical)) {
    kernel_root_unlock(flags); return false;
  }
  // All fallible work precedes publication. No hardware selection changes.
  unsigned int n = roots->count;
  roots->spaces[n] = (mmu_address_space_t *)d->space;
  roots->owners[n] = d; roots->generations[n] = generation;
  roots->count++;
  kernel_root_unlock(flags); return true;
}

bool kernel_roots_remove(kernel_roots_t *roots, const user_space_t *d,
    uint64_t generation) {
  if (!roots || !d || !generation || roots->count < 3 ||
      roots->count > KERNEL_ROOT_CAPACITY ||
      !user_space_retiring(d, generation) ||
      roots->active != roots->spaces[0]) return false;
  unsigned int n = 3;
  for (; n < roots->count; n++)
    if (roots->owners[n] == d && roots->generations[n] == generation) break;
  if (n == roots->count) return false;
  uint64_t flags = kernel_root_lock();
  if (!kernel_roots_valid(roots) ||
      !kernel_root_hw_valid(roots->active->root_physical)) {
    kernel_root_unlock(flags); return false;
  }
  // Withdraw eligibility before the mandatory invalidation, even though
  // idle is already active. No physical release has occurred yet.
  for (unsigned int i = n + 1; i < roots->count; i++) {
    roots->spaces[i-1] = roots->spaces[i];
    roots->owners[i-1] = roots->owners[i];
    roots->generations[i-1] = roots->generations[i];
  }
  n = --roots->count;
  roots->spaces[n] = NULL; roots->owners[n] = NULL; roots->generations[n] = 0;
  kernel_root_write(roots->active->root_physical);
  if (!kernel_root_hw_valid(roots->active->root_physical)) kernel_root_fatal();
  kernel_root_unlock(flags); return true;
}
