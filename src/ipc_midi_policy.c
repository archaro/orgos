#include "ipc_internal.h"
#include "ipc_abi.h"
#include "el0_context.h"
#include "observation_wire.h"
#include "midi_abi.h"
#include "midi_auto.h"
#include "usb_enumerate.h"
#include "timer.h"
#include "application_authority.h"
#include "syscall_abi.h"

_Static_assert(USB_MANAGED_DEVICE_CAPACITY == 4, "Policy pending count bound");
_Static_assert(IPC_MIDI_AUTO_STATUS_SIZE <= IPC_MAX_REPLY,
    "Policy reply fits staged transport");

ipc_result_t ipc_midi_policy(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity) {
  if (!el0_context_application_claim(sender,NULL))
    return (ipc_result_t){SYSCALL_EACCES, 0};
  bool set = operation == IPC_MIDI_SET_AUTO_ENABLED;
  bool detail = operation == IPC_MIDI_AUTO_DETAIL;
  if (!set && !detail && operation != IPC_MIDI_AUTO_STATUS)
    return (ipc_result_t){SYSCALL_ENOSYS, 0};
  if ((set && !application_authority_authorized(APPLICATION_GRANT_MIDI_POLICY,sender)) ||
      (detail && !application_authority_authorized(APPLICATION_GRANT_OBSERVATION,sender)))
    return (ipc_result_t){SYSCALL_EACCES, 0};
  if (length != (set ? 8U : 0U) ||
      (set && (!request || obs_get32(request) > 1 || obs_get32(request + 4))))
    return (ipc_result_t){SYSCALL_EINVAL, 0};
  size_t size = set ? IPC_MIDI_SET_AUTO_ENABLED_SIZE :
      detail ? IPC_MIDI_AUTO_DETAIL_SIZE : IPC_MIDI_AUTO_STATUS_SIZE;
  if (capacity < size)
    return (ipc_result_t){SYSCALL_ENOBUFS, 0};
  midi_auto_info_t info;
  if (!midi_auto_get_info(&info)) {
    obs_publish(reply, size, OBS_UNAVAILABLE, NULL);
    return (ipc_result_t){SYSCALL_OK, size};
  }
  uint64_t values[14] = {0};
  if (set) {
    bool enabled = obs_get32(request) != 0;
    uint64_t started = timer_now_us();
    midi_auto_set_enabled(enabled); // Scalar policy only; no owner changes.
    values[1] = timer_now_us() - started;
    values[0] = enabled;
  } else if (detail) {
    values[0] = info.last_generation;
  } else {
    values[0] = info.enabled;
    values[1] = info.attempts;
    values[2] = info.started;
    values[3] = info.skipped;
    values[4] = info.failed;
    values[5] = info.output_started;
    values[6] = info.output_skipped;
    values[7] = info.output_failed;
    values[8] = info.input_retries;
    values[9] = info.output_retries;
    values[10] = info.input_terminal;
    values[11] = info.output_terminal;
    values[12] = info.input_pending;
    values[13] = info.output_pending;
  }
  obs_publish(reply, size, OBS_PRESENT, values);
  return (ipc_result_t){SYSCALL_OK, size};
}
