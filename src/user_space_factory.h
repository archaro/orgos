#pragma once
#include "user_space.h"

#include "process_limits.h"
#define USER_SPACE_FACTORY_CAPACITY PROCESS_CAPACITY
#define USER_SPACE_ALLOCATIONS 7U
#define USER_SPACE_PHYSICAL_PAGES 10U

typedef struct { unsigned int slot; uint64_t generation; } user_space_ref_t;
typedef struct {
  user_space_ref_t owner;
  uint64_t token;
  const user_space_t *space; // Borrowed only until exact release succeeds.
} user_space_borrow_t;
typedef enum {
  USER_SPACE_OK, USER_SPACE_REJECTED, USER_SPACE_UNAVAILABLE,
  USER_SPACE_FAILED, USER_SPACE_CORRUPT
} user_space_result_t;

typedef enum {
  USER_SPACE_APPLICATION, // Zero private extents, restore image data template.
  USER_SPACE_DIAGNOSTIC   // Development only: entirely zero private extents.
} user_space_contents_t;

// Foreground/idle/quiescent only. Outputs change only on success. Creates
// and registers a complete space; no process identity, grant or execution.
user_space_result_t user_space_create(const application_t *application,
    user_space_contents_t contents,
    user_space_ref_t *created);
// One scoped borrow per unattached space. Exact generation+token guards same-record
// reuse AND repeated borrows of one generation. No stale pointer authority.
bool user_space_borrow(user_space_ref_t owner, user_space_borrow_t *borrow);
bool user_space_return(user_space_borrow_t borrow);
// Observational exclusion for trusted launch, including idle scoped borrows.
bool user_space_borrows_active(void);
// Rejects active/borrowed/attached/claimed spaces before any mutation.
// CORRUPT means invariant failure: no unsafe pages are released; the record
// is never silently recycled. Attached process release is private to the
// process owner, after finalized evidence and authoritative reclamation.
user_space_result_t user_space_destroy(user_space_ref_t owner);

// MMU/construction-owner boundary, not process or observation authority.
bool user_space_registration_valid(const user_space_t *d,
    uint64_t generation);
bool user_space_lease_valid(user_space_borrow_t borrow);
bool user_space_retiring(const user_space_t *d, uint64_t generation);

// Bounded S1E0R/W and descriptor observations; never executes EL0 code.
bool user_space_mapping_probe(user_space_borrow_t selected,
    user_space_borrow_t peer);

// Copied ledger totals, not allocation capabilities. Categories are disjoint;
// quarantine includes incomplete or uncertain releases. Metadata is a subset
// of the permanent kernel reservation, never additional allocated pages.
typedef struct {
  uint64_t pages, live_pages, retained_pages, quarantined_pages, unadmitted_pages;
  uint64_t metadata_bytes;
} user_space_accounting_t;
bool user_space_get_accounting(user_space_accounting_t *accounting);
