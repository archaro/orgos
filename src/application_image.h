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

typedef enum {
  APPLICATION_CONSOLE = 1, APPLICATION_DIAGNOSTIC = 2
} application_selector_t;
#define APPLICATION_CATALOGUE_CAPACITY 2U

typedef struct {
  application_selector_t selector;
  const char *name;
  const unsigned char *payload_start, *payload_end;
  application_image_t image;
} application_t;

_Static_assert(sizeof(application_image_t) == 224 &&
    sizeof(application_t) == 256 && offsetof(application_t, image) == 32,
    "Catalogue linked-image audit layout");

// Boot-only complete validation, before catalogue availability is published.
// The immutable catalogue is firmware-resident; membership grants no authority.
bool application_catalogue_init(void);
unsigned int application_catalogue_count(void);
const application_t *application_catalogue_at(unsigned int index);
const application_t *application_catalogue_lookup(application_selector_t selector);
bool application_catalogue_contains(const application_t *application);
const application_t *application_image_owner(const application_image_t *image);
// Fast canonical membership after complete boot validation. No payload hash
// or unrelated-image traversal occurs at mapping or syscall boundaries.
bool application_image_valid(const application_image_t *image);
// Validate a supplied copy against this entry's own linked extent AND exact
// canonical descriptor. Equal digest alone never establishes field identity.
bool application_image_descriptor_valid(const application_t *application,
    const application_image_t *image);
// Aggregate physical storage, including inter-image padding, not a mapping.
extern const unsigned char __application_storage_start[], __application_storage_end[];
