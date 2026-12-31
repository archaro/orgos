#pragma once

#include "user_space_factory.h"
#include "process_ref.h"

// Private process/factory ownership boundary. Attachment is distinct from a
// diagnostic borrow and remains installed through termination and release.
bool user_space_attach(user_space_ref_t owner, process_ref_t process,
    const user_space_t **space);
const user_space_t *user_space_process_space(user_space_ref_t owner,
    process_ref_t process);
// Lightweight association check for selection; entry still audits ownership,
// physical allocations and mappings through user_space_process_space().
bool user_space_process_associated(user_space_ref_t owner,
    process_ref_t process, const user_space_t *space);
user_space_result_t user_space_destroy_process(user_space_ref_t owner,
    process_ref_t process);

// The process owner authorizes release only after finalized evidence and
// authoritative reclamation, or for its unpublished creation candidate.
bool el0_context_release_space(process_ref_t process, user_space_ref_t owner);
bool user_space_process_retiring(const user_space_t *space, uint64_t generation);
