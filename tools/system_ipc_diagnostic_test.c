// Exercise production diagnostic sequences, including their private helpers.
// Execution/claim edges are modeled by system_information_test.c; controlled
// copying, staged transport, system/policy handlers and grants are real.
#include <assert.h>
#include <stdio.h>
#include "../src/development/console_ipc.c"
#include "el0_context.h"
#include "../src/observation_wire.h"

void system_ipc_diagnostic_test(void) {
  checks = failures = cases_run = 0;
  mmu_get_info(&kernel_mmu);
  system_cases();
  policy_cases();
  unsigned int before = cases_run;
  usb_midi_observation_cases();
  assert(cases_run - before == 5); // Both ungranted and fresh granted phases.
  printf("System/USB/MIDI IPC diagnostic sequences: %u cases, %u failures\n",
      cases_run, failures);
  fflush(stdout);
  assert(!failures);
}

// Fixed observation edges for the sequencing regression. The separate USB/MIDI
// protocol fixture exercises the production observation handlers and codecs.
static usb_auto_enum_info_t automatic = {.enabled=true};

bool usb_auto_enum_get_info(usb_auto_enum_info_t *info) {
  *info = automatic;
  return true;
}

void usb_auto_enum_set_enabled(bool enabled) {
  automatic.enabled = enabled;
  if (enabled)
    automatic.pending = true;
}

bool terminal_syscall_authorized(unsigned int id) {
  (void)id;
  return false;
}

bool xhci_resource_get_info(xhci_resource_info_t *info) {
  *info = (xhci_resource_info_t){.downstream_capacity=4};
  return true;
}

bool midi_output_loss_get_info(midi_output_loss_info_t *info) {
  *info = (midi_output_loss_info_t){.not_submitted=13,
    .submitted_unconfirmed=7};
  return true;
}

ipc_result_t ipc_usb_observation(unsigned int id, uint64_t op,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t cap) {
  (void)request;
  if (!el0_context_application_claim(id,NULL))
    return (ipc_result_t){SYSCALL_EACCES, 0};
  if (op != IPC_USB_CONTROLLER && op != IPC_USB_RESOURCES)
    return (ipc_result_t){SYSCALL_ENOSYS, 0};
  if (length)
    return (ipc_result_t){SYSCALL_EINVAL, 0};
  size_t size = op == IPC_USB_RESOURCES ? IPC_USB_RESOURCES_SIZE :
      IPC_USB_CONTROLLER_SIZE;
  if (cap < size)
    return (ipc_result_t){SYSCALL_ENOBUFS, 0};
  uint64_t values[OBS_MAX_FIELDS] = {4};
  obs_publish(reply, size, OBS_PRESENT, values);
  return (ipc_result_t){SYSCALL_OK, size};
}

ipc_result_t ipc_usb_service(unsigned int id, uint64_t op,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t cap) {
  return op <= IPC_USB_SET_AUTO_ENABLED ?
      ipc_usb(id, op, request, length, reply, cap) :
      ipc_usb_observation(id, op, request, length, reply, cap);
}

ipc_result_t ipc_midi_observation(unsigned int id, uint64_t op,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t cap) {
  (void)request;
  if (!el0_context_application_claim(id,NULL) ||
      !application_authority_authorized(APPLICATION_GRANT_OBSERVATION,id))
    return (ipc_result_t){SYSCALL_EACCES, 0};
  if (op != IPC_MIDI_OUTPUT_LOSSES)
    return (ipc_result_t){SYSCALL_ENOSYS, 0};
  if (length)
    return (ipc_result_t){SYSCALL_EINVAL, 0};
  if (cap < IPC_MIDI_OUTPUT_LOSSES_SIZE)
    return (ipc_result_t){SYSCALL_ENOBUFS, 0};
  uint64_t values[OBS_MAX_FIELDS] = {13, 7};
  obs_publish(reply, IPC_MIDI_OUTPUT_LOSSES_SIZE, OBS_PRESENT, values);
  return (ipc_result_t){SYSCALL_OK, IPC_MIDI_OUTPUT_LOSSES_SIZE};
}
