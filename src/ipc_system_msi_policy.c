#include "ipc_internal.h"
#include "ipc_abi.h"
#include "el0_context.h"
#include "observation_wire.h"
#include "system_abi.h"
#include "system_authority.h"
#include "syscall_abi.h"
#include "usb.h"
#include "timer.h"

_Static_assert(IPC_SYSTEM_SET_MSI_MODE_SIZE <= IPC_MAX_REPLY,
    "Policy reply fits staged transport");

ipc_result_t ipc_system_msi_policy(unsigned int sender,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity) {
  if (!el0_context_application_claim(sender,NULL) ||
      !system_msi_authority_authorized(sender))
    return (ipc_result_t){SYSCALL_EACCES, 0};
  if (length != 8 || !request || obs_get32(request) > 1 ||
      obs_get32(request + 4))
    return (ipc_result_t){SYSCALL_EINVAL, 0};
  if (capacity < IPC_SYSTEM_SET_MSI_MODE_SIZE)
    return (ipc_result_t){SYSCALL_ENOBUFS, 0};
  usb_msi_mode_info_t before, after;
  if (!usb_msi_mode_get_info(&before)) {
    obs_publish(reply, IPC_SYSTEM_SET_MSI_MODE_SIZE, OBS_UNAVAILABLE, NULL);
    return (ipc_result_t){SYSCALL_OK, IPC_SYSTEM_SET_MSI_MODE_SIZE};
  }
  bool requested = obs_get32(request) != 0;
  bool available_before = usb_service_available();
  // The owner performs bounded register work and event draining, with no
  // intentional waits, synchronous submissions or application callbacks.
  uint64_t started = timer_now_us();
  bool succeeded = usb_msi_mode_set(requested);
  uint64_t owner_us = timer_now_us() - started;
  usb_msi_mode_get_info(&after); // Non-failing scalar copy for a valid pointer.
  uint32_t outcome;
  if (after.disarm_failed)
    outcome = IPC_SYSTEM_MSI_UNCERTAIN;
  else if (!succeeded)
    outcome = requested && (before.enabled || !available_before) ?
        IPC_SYSTEM_MSI_REJECTED : IPC_SYSTEM_MSI_FAILED;
  else if (requested && after.enabled && !after.faulted)
    outcome = IPC_SYSTEM_MSI_ENABLED;
  else if (!requested && !after.enabled)
    outcome = before.enabled ? IPC_SYSTEM_MSI_DISABLED_VERIFIED :
        IPC_SYSTEM_MSI_ALREADY_DISABLED;
  else
    outcome = IPC_SYSTEM_MSI_FAILED;
  uint64_t values[] = {outcome, requested, succeeded, after.enabled,
    after.faulted, after.disarm_failed, usb_service_available(),
    before.enabled, after.fault_stage, owner_us};
  obs_publish(reply, IPC_SYSTEM_SET_MSI_MODE_SIZE, OBS_PRESENT, values);
  return (ipc_result_t){SYSCALL_OK, IPC_SYSTEM_SET_MSI_MODE_SIZE};
}
