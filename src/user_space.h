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
// Borrowed read-only after static provisioning; no mutable admitted maps.
typedef struct {
  const mmu_address_space_t *space;
  const application_image_t *image;
  const mmu_table_ref_t *tables;
  user_backing_t writable, stack;
  user_diagnostic_mapping_t diagnostic;
} user_space_t;

// Static provisioning only. Storage and linker reservations remain permanent.
// The getter exposes read-only metadata; use it only after boot init.
bool user_space_static_init(const kernel_layout_t *layout);
const user_space_t *user_space_static(unsigned int slot);
// Validate against independent immutable linked storage anchors, including
// cross-space exclusivity. Self-consistent supplied fields are not proof.
bool user_space_owned(const user_space_t *description);
// Full policy audit also rechecks permanent linked layout and image metadata.
bool user_space_policy_valid(const user_space_t *description);
bool user_space_reservations_valid(const kernel_layout_t *layout);
