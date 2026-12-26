// Native-only storage observation for the modeled pointer/PA boundary.
// All provisioning and validation below is the production implementation.
#include "../src/user_space.c"

const void *native_user_table_storage(unsigned int slot) {
  return slot < 2 ? pages[slot] : NULL;
}
