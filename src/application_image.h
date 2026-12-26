#pragma once

#include "address.h"
#include "el0_layout.h"
#include <stdbool.h>
#include <stddef.h>

typedef struct { vaddr_t start, end; } application_range_t;
typedef struct {
  vaddr_t start, end, mapping_end, capacity_end;
  uint64_t payload_offset;
  const unsigned char *backing; // Trusted high alias, never a user VA.
} application_immutable_t;

typedef struct { unsigned char bytes[32]; } application_identity_t;

typedef struct {
  application_identity_t identity; // Build digest of payload and image layout.
  vaddr_t entry;
  application_immutable_t text, constants;
  vaddr_t data_start;
  uint64_t data_size, data_offset;
  // For size zero this is the payload-end marker, not accessible backing.
  const unsigned char *data_template;
  application_range_t bss, writable, stack;
  uint64_t payload_size;
} application_image_t;

extern const application_image_t application_image;
extern const unsigned char __app_payload_start[], __app_payload_end[];

// Static placement validation; no ELF parsing or application admission.
bool application_image_valid(void);
// Kernel-private validation of a descriptor copy against the sole linked
// payload/layout. Does not install, admit or modify an image. Diagnostics
// may reject malformed copies without changing immutable production state.
bool application_image_descriptor_valid(const application_image_t *image);
