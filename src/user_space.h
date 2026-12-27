#pragma once

#include "application_image.h"
#include "kernel_layout.h"

#define KERNEL_USER_TABLES 5U

typedef struct {
  kernel_range_t physical;
  unsigned char *alias; // Trusted high alias of the complete private extent.
} user_backing_t;

typedef struct {
  application_range_t range;
  paddr_t physical;
  bool executable;
} user_diagnostic_mapping_t;

// Expected policy and ownership, independent of actual table descriptors.
// Root identity is tables[0].physical; the selected object must match it.
// Views need exact process attachment or a scoped diagnostic factory borrow.
// No mutable admitted maps.
typedef struct {
  const mmu_address_space_t *space;
  const application_image_t *image;
  const mmu_table_ref_t *tables;
  user_backing_t writable, stack;
  user_diagnostic_mapping_t diagnostic;
} user_space_t;

// Pin permanent kernel reservations before allocator-backed construction.
bool user_space_init(const kernel_layout_t *layout);
// Allocation-ledger validation, including exact aliases and exclusivity.
// Self-consistent supplied fields and matching PAs are not ownership proof.
bool user_space_owned(const user_space_t *description);
bool user_space_policy_valid(const user_space_t *description);

// Permanent boot layout, borrowed only by the construction owner.
const kernel_layout_t *user_space_boot_layout(void);
