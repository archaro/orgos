#include "user_space.h"
#include "kernel_map.h"
#include "user_space_factory.h"

// Pinned permanent kernel layout. Every user extent is factory-ledger owned.
static const kernel_layout_t *boot_layout;
bool user_space_init(const kernel_layout_t *layout) {
  if (boot_layout || !kernel_layout_valid(layout)) return false;
  boot_layout=layout;return true;
}
const kernel_layout_t *user_space_boot_layout(void) { return boot_layout; }
bool user_space_owned(const user_space_t *space) {
  return user_space_factory_owned(space,boot_layout);
}
bool user_space_policy_valid(const user_space_t *space) {
  return kernel_layout_valid(boot_layout) && user_space_owned(space) &&
      application_image_valid(space->image);
}
