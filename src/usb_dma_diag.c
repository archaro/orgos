#include "usb_dma_diag.h"
#include "usb.h"
#include "usb_enumerate.h"
#include "xhci_dma_diag.h"
#include "midi_output.h"
#include "usb_midi_rx.h"

bool usb_dma_diag_start(uint32_t generation, paddr_t physical,
    bool input, const uint8_t *data, uint32_t length) {
  usb_device_t device = {0};
  usb_device_t slot = {0};
  usb_device_t connection = {0};
  usb_enum_info_t enumeration = {0};
  if (!usb_service_available() || !generation ||
      !usb_get_device_by_generation(generation, &device) ||
      device.state != USB_DEVICE_ACTIVE || !device.slot_id ||
      !usb_get_device_by_slot(device.slot_id, &slot) ||
      slot.generation != generation ||
      !usb_get_device_by_connection(device.root_port,
          device.parent_slot, device.parent_port, &connection) ||
      connection.generation != generation ||
      connection.slot_id != device.slot_id ||
      !usb_get_enumeration_generation(generation, &enumeration) ||
      enumeration.result != USB_ENUM_OK ||
      enumeration.slot_id != device.slot_id ||
      enumeration.hub_port != device.parent_port)
    return false;

  // A stopped producer can still retain queued output and SysEx state.
  // Require a generation never acquired by either production service.
  midi_output_info_t output = {0};
  if ((midi_output_get_info(generation, &output) &&
       output.state != MIDI_OUTPUT_IDLE) ||
      usb_midi_rx_owns_generation(generation))
    return false;

  return xhci_dma_diag_start(device.slot_id, generation,
      physical, input, data, length);
}

bool usb_dma_diag_retire(uint32_t generation) {
  xhci_dma_diag_info_t info = {0};
  usb_device_t device = {0};
  if (!xhci_dma_diag_get(&info) || info.generation != generation ||
      info.reclaimed ||
      !usb_get_device_by_generation(generation, &device) ||
      device.slot_id != info.slot_id ||
      (device.state != USB_DEVICE_ACTIVE &&
       device.state != USB_DEVICE_DISCONNECTING))
    return false;

  usb_lifecycle_run_info_t run = {0};
  if (usb_lifecycle_get_run_info_generation(generation, &run) &&
      run.state == USB_LIFECYCLE_RUN_ARMED)
    return true;
  // Admission first: a rejected lifecycle must not abandon a live binding.
  if (!usb_lifecycle_arm_generation(generation))
    return false;
  return usb_device_quiesce_dma_diagnostic(generation);
}
