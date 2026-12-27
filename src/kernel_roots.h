#pragma once
#include "user_space_factory.h"
#include "process_space.h"
#define KERNEL_PERMANENT_ROOTS 1U
#define KERNEL_ROOT_CAPACITY (KERNEL_PERMANENT_ROOTS + USER_SPACE_FACTORY_CAPACITY)
typedef struct {
  mmu_address_space_t *spaces[KERNEL_ROOT_CAPACITY], *active;
  const user_space_t *owners[KERNEL_ROOT_CAPACITY]; // Idle has no user owner.
  uint64_t generations[KERNEL_ROOT_CAPACITY]; // Idle = 0; every user root has a factory generation.
  unsigned int count; // Dense registered set; never scan unused capacity.
} kernel_roots_t;
bool kernel_roots_valid(const kernel_roots_t *roots);
bool kernel_roots_users_valid(const kernel_roots_t *roots, bool full);
bool kernel_roots_select_idle(kernel_roots_t *roots);
bool kernel_roots_select_borrowed(kernel_roots_t *roots, user_space_borrow_t borrow);
bool kernel_roots_select_process(kernel_roots_t *roots, process_ref_t process);
bool kernel_roots_add(kernel_roots_t *roots, const user_space_t *owner,
    uint64_t generation);
bool kernel_roots_remove(kernel_roots_t *roots, const user_space_t *owner,
    uint64_t generation);
// Hardware owner supplies the one current registry, NULL before MMU ready.
kernel_roots_t *kernel_roots_current(void);
uint64_t kernel_root_lock(void);
void kernel_root_unlock(uint64_t flags);
bool kernel_root_hw_valid(paddr_t expected);
void kernel_root_write(paddr_t root); // Unconditional DSB/TTBR/TLBI/DSB/ISB.
__attribute__((noreturn)) void kernel_root_fatal(void);

// Factory-private publication/removal. Removal always invalidates all EL1
// translations through the established no-ASID sequence before returning.
bool kernel_roots_register_user(const user_space_t *space, uint64_t generation);
bool kernel_roots_unregister_user(const user_space_t *space, uint64_t generation);
