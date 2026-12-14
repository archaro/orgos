// Standalone host protocol check. No target execution or scheduler mutation.
#include <orgos/usb.h>
#include <orgos/ipc.h>

static unsigned char wire[20];
static size_t actual = 20;
static orgos_status_t status;
static unsigned int calls, failures;
static bool set_value;

orgos_ipc_result_t orgos_ipc_call(uint64_t endpoint, uint64_t operation,
    const void *request, size_t length, void *reply, size_t capacity) {
  calls++;
  if (operation == 1) {
    if (endpoint != 4 || !request || length != 1 || reply || capacity ||
        (request && ((const unsigned char *)request)[0] !=
            (set_value ? 1 : 0)))
      failures++;
    return (orgos_ipc_result_t){status, actual};
  }
  if (endpoint != 4 || operation || request || length || capacity != 20)
    failures++;
  if (capacity >= 20)
    for (unsigned int i = 0; i < 20; i++)
      ((unsigned char *)reply)[i] = wire[i];
  return (orgos_ipc_result_t){status, actual};
}

static orgos_usb_auto_result_t query(void) {
  unsigned int before = calls;
  orgos_usb_auto_result_t result = orgos_usb_get_auto_status();
  if (calls != before + 1)
    failures++;
  return result;
}

static void rejected(orgos_status_t expected) {
  orgos_usb_auto_result_t result = query();
  const orgos_usb_auto_info_t *info = &result.info;
  if (result.status != expected || info->enabled || info->pending ||
      info->last_result_valid || info->attempts || info->successes ||
      info->failures || info->last_result)
    failures++;
}

static void setter(bool enabled, orgos_status_t expected) {
  set_value = enabled;
  unsigned int before = calls;
  if (orgos_usb_set_auto_enabled(enabled) != expected || calls != before + 1)
    failures++;
}

int main(void) {
  orgos_usb_auto_result_t result = query();
  if (result.status || result.info.enabled || result.info.pending ||
      result.info.last_result_valid || result.info.attempts ||
      result.info.successes || result.info.failures || result.info.last_result)
    failures++;
  wire[0] = wire[1] = wire[2] = 1;
  for (unsigned int i = 4; i < 16; i++)
    wire[i] = 255;
  wire[16] = 0x67;
  wire[17] = 0x45;
  wire[18] = 0x23;
  wire[19] = 0x81; // Unfamiliar valid result is preserved, not rejected.
  result = query();
  if (result.status || !result.info.enabled || !result.info.pending ||
      !result.info.last_result_valid || result.info.attempts != UINT32_MAX ||
      result.info.successes != UINT32_MAX ||
      result.info.failures != UINT32_MAX ||
      result.info.last_result != UINT32_C(0x81234567))
    failures++;
  for (unsigned int i = 4; i < 8; i++)
    wire[i] = 0; // Validity survives attempts zero; no counter invariant.
  result = query();
  if (result.status || !result.info.last_result_valid || result.info.attempts)
    failures++;
  actual = 19;
  rejected(SYSCALL_EINVAL);
  actual = 21;
  rejected(SYSCALL_EINVAL);
  actual = 20;
  for (unsigned int i = 0; i < 3; i++) {
    wire[i] = 2;
    rejected(SYSCALL_EINVAL);
    wire[i] = 1;
  }
  wire[3] = 1;
  rejected(SYSCALL_EINVAL);
  wire[3] = 0;
  wire[2] = 0;
  rejected(SYSCALL_EINVAL); // Invalid last-result must be canonical zero.
  for (unsigned int i = 16; i < 20; i++)
    wire[i] = 0;
  result = query();
  if (result.status || result.info.last_result_valid ||
      result.info.last_result)
    failures++;
  wire[3] = 255; // Ordinary error takes precedence over decoding bad data.
  status = SYSCALL_EACCES;
  rejected(status);
  status = SYSCALL_ENOENT;
  rejected(status);
  status = SYSCALL_OK;
  actual = 0;
  setter(false, SYSCALL_OK);
  setter(true, SYSCALL_OK);
  status = SYSCALL_EACCES;
  actual = 1;
  setter(true, SYSCALL_EACCES);
  status = SYSCALL_OK;
  setter(false, SYSCALL_EINVAL); // Possible applied change: never retry.
  return failures ? 1 : 0;
}
