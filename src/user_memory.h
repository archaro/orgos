#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "address.h"

typedef enum {
  USER_MEMORY_READ,
  USER_MEMORY_WRITE
} user_memory_access_t;

// Foreground only, with no active EL0 transition and idle TTBR0. Only the
// selected READY/YIELDED/SYSCALL context's stack admits either direction.
// APPLICATION also admits its full private data/BSS region in both
// directions, and actual constant content for reads only. DIAGNOSTIC
// remains stack-only. Text and immutable padding are never admitted.
// Includes claimed foreground syscalls. Reject zero length and ranges
// not wholly inside one logical region, even across adjacent mappings.
// User addresses are numeric VAs, never pointers or physical addresses.
bool user_memory_validate(unsigned int id, vaddr_t address, size_t length,
    user_memory_access_t access);

// Validate the entire range before touching either buffer. Rejection has
// no side effects. Kernel buffers must be non-NULL, valid for length bytes
// and nonoverlapping with the selected backing (memcpy contract). These
// trusted buffers are not validated or fault-contained by this interface.
// No root switch, user-VA dereference, allocation or exception recovery.
bool user_memory_copy_from(unsigned int id, void *destination,
    vaddr_t source, size_t length);
bool user_memory_copy_to(unsigned int id, vaddr_t destination,
    const void *source, size_t length);
