#include "ipc_internal.h"
#include "el0_context.h"
#include "ipc_abi.h"
#include "ipc_usb_codec.h"
#include "usb_hardware_authority.h"
#include "application_authority.h"
#include "observation_wire.h"
#include "syscall_abi.h"
#include "timer.h"

_Static_assert(IPC_USB_REQUEST_INFO_SIZE == IPC_MAX_REPLY,
    "Request information fits staged transport exactly");

ipc_result_t ipc_usb_requests(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity) {
  uint64_t handler_started = timer_now_us();
  if (!el0_context_application_claim(sender,NULL)) return (ipc_result_t){SYSCALL_EACCES, 0};
  size_t expected, size;
  bool submit = operation >= IPC_USB_REQUEST_ENUMERATE &&
      operation <= IPC_USB_REQUEST_LIFECYCLE_REFRESH;
  if (submit) { expected = 32; size = IPC_USB_REQUEST_SUBMIT_SIZE; }
  else switch (operation) {
    case IPC_USB_REQUEST_TARGET: expected = 8; size = IPC_USB_REQUEST_TARGET_SIZE; break;
    case IPC_USB_REQUEST_DISCOVER: expected = 8; size = IPC_USB_REQUEST_INFO_SIZE; break;
    case IPC_USB_REQUEST_INSPECT: expected = 16; size = IPC_USB_REQUEST_INFO_SIZE; break;
    case IPC_USB_REQUEST_ACKNOWLEDGE: expected = 16; size = IPC_USB_REQUEST_ACK_SIZE; break;
    case IPC_USB_REQUEST_TIMING: expected = 16; size = IPC_USB_REQUEST_TIMING_SIZE; break;
    default: return (ipc_result_t){SYSCALL_ENOSYS, 0};
  }
  bool hardware = usb_hardware_authority_authorized(sender);
  bool observer = application_authority_authorized(APPLICATION_GRANT_OBSERVATION,sender);
  if ((submit || operation == IPC_USB_REQUEST_ACKNOWLEDGE) ? !hardware :
      (!hardware && !observer)) return (ipc_result_t){SYSCALL_EACCES, 0};
  if (length != expected || !request ||
      (!submit && obs_get32(request + 4)) ||
      (submit && obs_get64(request + 24)))
    return (ipc_result_t){SYSCALL_EINVAL, 0};
  if (capacity < size) return (ipc_result_t){SYSCALL_ENOBUFS, 0};
  uint32_t port = obs_get32(request);
  uint64_t id = expected == 16 ? obs_get64(request + 8) : 0;
  if (!port || port > 4 || (expected == 16 && !id))
    return (ipc_result_t){SYSCALL_EINVAL, 0};
  uint32_t result = OBS_PRESENT;
  uint64_t v[31] = {0};
  if (submit) {
    usb_request_target_t target = {.port=port, .epoch=obs_get32(request + 4),
      .generation=obs_get32(request + 8), .index=obs_get32(request + 12),
      .incarnation=obs_get64(request + 16)};
    if (target.index > 4 || (target.index == 4 && (target.incarnation || target.generation)) ||
        (target.index < 4 && !target.incarnation) ||
        ((operation == IPC_USB_REQUEST_RECOVER || operation == IPC_USB_REQUEST_LIFECYCLE_REFRESH) &&
         (!target.generation || target.index == 4)))
      return (ipc_result_t){SYSCALL_EINVAL, 0};
    usb_request_operation_t native=operation==IPC_USB_REQUEST_ENUMERATE ?
        USB_REQUEST_ENUMERATION : operation==IPC_USB_REQUEST_RECOVER ?
        USB_REQUEST_RECOVERY : operation==IPC_USB_REQUEST_HUB_REFRESH ?
        USB_REQUEST_HUB : USB_REQUEST_LIFECYCLE;
    usb_request_adoption_t adoption=usb_requests_submit(sender,native,&target);
    v[0] = ipc_usb_request_admission_code(adoption.admission); v[1] = adoption.id; v[2] = port; v[3] = adoption.reason;
    obs_publish(reply, size, OBS_PRESENT, v);
    if (adoption.id)
      usb_requests_submission_time(port, adoption.id, timer_now_us() - handler_started);
    return (ipc_result_t){SYSCALL_OK, size};
  }
  if (operation == IPC_USB_REQUEST_TARGET) {
    usb_request_target_t target;
    if (!usb_requests_target(port, &target)) result = OBS_UNAVAILABLE;
    else {
      v[0] = target.port; v[1] = target.epoch; v[2] = target.index;
      v[3] = target.incarnation; v[4] = target.generation; v[5] = target.available;
    }
  } else if (operation == IPC_USB_REQUEST_ACKNOWLEDGE) {
    usb_request_ack_t outcome;
    result = usb_requests_acknowledge(sender, port, id, &outcome);
    v[0] = ipc_usb_request_ack_code(outcome); v[1] = id; v[2] = port;
  } else if (operation == IPC_USB_REQUEST_TIMING) {
    usb_request_timing_t i;
    result = usb_requests_timing(sender, port, id, &i);
    v[0] = i.id; v[1] = i.submission_us; v[2] = i.admission_delay_us;
    v[3] = i.owner_us; v[4] = i.completion_to_inspection_us;
    v[5] = i.inspected; v[6] = i.maximum_midi_gap_us;
    v[7] = i.midi_passes; v[8] = i.maximum_midi_gap_valid;
  } else {
    usb_request_info_t i;
    result = usb_requests_inspect(sender, port, id,
        operation == IPC_USB_REQUEST_DISCOVER, &i);
    v[0] = i.id;
    v[1] = i.port;
    v[2] = ipc_usb_request_operation_code(i.operation);
    v[3] = ipc_usb_request_state_code(i.state);
    v[4] = ipc_usb_request_outcome_code(i.outcome);
    v[5] = i.requester_context;
    v[6] = i.requester_instance;
    v[7] = i.expected_epoch;
    v[8] = i.expected_index;
    v[9] = i.expected_incarnation;
    v[10] = i.expected_generation;
    v[11] = i.queued_us;
    v[12] = i.started_us;
    v[13] = i.finished_us;
    v[14] = i.replacements;
    v[15] = i.unacknowledged_displacements;
    v[16] = i.acknowledged;
    v[17] = i.owner_entered;
    v[18] = ipc_usb_request_subsystem_code(&i);
    v[19] = ipc_usb_request_detail_code(&i);
    v[20] = ipc_usb_request_progress_code(&i);
    v[21] = i.observed_index;
    v[22] = i.observed_incarnation;
    v[23] = i.observed_generation;
    v[24] = i.observation_us;
    v[25] = i.status;
    v[26] = i.change;
    v[27] = i.notification_sequence;
    v[28] = i.notification_status;
    v[29] = i.notification_change;
    v[30] = i.connection_owner;
  }
  if (result == OBS_STALE) return (ipc_result_t){SYSCALL_EACCES, 0};
  obs_publish(reply, size, result, v);
  return (ipc_result_t){SYSCALL_OK, size};
}
