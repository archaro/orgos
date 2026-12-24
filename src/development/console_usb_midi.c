#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "console_output.h"
#include "development_procedures.h"
#include "timer.h"
#include "page.h"
#include "xhci.h"
#include "xhci_transfer.h"
#include "usb.h"
#include "usb_enumerate.h"
#include "usb_midi.h"
#include "usb_midi_rx.h"
#include "midi_output.h"
#include "usb_midi_test.h"

static void usb_test_delay_ms(uint32_t milliseconds) {
  uint64_t started = timer_now_us();
  uint64_t duration = (uint64_t)milliseconds * 1000ULL;
  while (timer_now_us() - started < duration) {
    usb_service();
    timer_delay_ms(1U);
  }
}

static bool usb_test_midi_active_generation(
    uint32_t generation, uint8_t expected_slot, usb_device_t *owner) {
  if (!owner)
    return false;
  *owner = (usb_device_t){0};
  if (!usb_service_available() || generation == 0U)
    return false;
  usb_device_t device = {0};
  usb_device_t by_slot = {0};
  usb_device_t by_connection = {0};
  usb_enum_info_t enumeration = {0};
  if (!usb_get_device_by_generation(generation, &device) ||
      device.state != USB_DEVICE_ACTIVE || device.slot_id == 0U ||
      device.root_port == 0U || device.parent_slot == 0U ||
      device.parent_port == 0U)
    return false;
  if (expected_slot != 0U && device.slot_id != expected_slot)
    return false;
  // The hardware slot must belong to exactly
  // the same device incarnation.
  if (!usb_get_device_by_slot(device.slot_id, &by_slot) ||
      by_slot.generation != generation ||
      by_slot.root_port != device.root_port ||
      by_slot.parent_slot != device.parent_slot ||
      by_slot.parent_port != device.parent_port)
    return false;
  // Physical-connection ownership must also
  // resolve uniquely to this generation and slot.
  if (!usb_get_device_by_connection( device.root_port, device.parent_slot,
          device.parent_port, &by_connection) ||
      by_connection.generation != generation ||
      by_connection.slot_id != device.slot_id)
    return false;
  // The completed enumeration must belong to
  // this same device and its MIDI endpoints.
  if (!usb_get_enumeration_generation( generation, &enumeration) ||
      enumeration.result != USB_ENUM_OK ||
      enumeration.slot_id != device.slot_id ||
      enumeration.hub_port != device.parent_port ||
      enumeration.vendor_id != device.vendor_id ||
      enumeration.product_id != device.product_id)
    return false;
  *owner = device;
  return true;
}



static bool usb_test_midi_out_select(uint32_t generation, usb_device_t *device,
    usb_midi_config_t *midi) {
  if (midi_output_owns_generation(generation)) {
    console_puts("Bulk OUT owned by the MIDI output service.\n");
    return false;
  }

  if (!usb_test_midi_active_generation(generation, 0U, device))
    return false;

  // Read the MIDI configuration associated
  // with the selected device incarnation.
  usb_enum_info_t enumeration = {0};
  if (!usb_get_enumeration_generation(generation, &enumeration) ||
      enumeration.result != USB_ENUM_OK ||
      enumeration.slot_id != device->slot_id ||
      enumeration.hub_port != device->parent_port)
    return false;

  *midi = enumeration.midi;
  return true;
}

void development_midiout(uint32_t generation, unsigned int cable) {

  usb_device_t device = {0};
  usb_midi_config_t midi = {0};
  if (!usb_test_midi_out_select(generation, &device, &midi)) {
    console_puts("No active USB-MIDI device or invalid arguments.\n");
    return;
  }
  const uint8_t on_message[3] = {
    0x90U, 0x3cU, 0x64U
  };
  const uint8_t off_message[3] = {
    0x80U, 0x3cU, 0x00U
  };
  uint8_t note_on[4] = {0};
  uint8_t note_off[4] = {0};
  if (!usb_midi_out_packet(&midi, cable, 0x09U, on_message, note_on) ||
      !usb_midi_out_packet(&midi, cable, 0x08U, off_message, note_off)) {
    console_printf("USB-MIDI cable %u unavailable "
        "(Bulk OUT jacks: %u, maximum supported: %u).\n",
        cable, (unsigned int)midi.bulk_out_jacks, USB_MIDI_MAX_CABLES);
    return;
  }
  console_printf("USB-MIDI target: generation %u, slot %u, cable %u\n",
      (unsigned int)device.generation, (unsigned int)device.slot_id, cable);
  console_printf("  Available cables: %u\n",
      (unsigned int)midi.bulk_out_jacks);
  console_printf("  Note On packet : %02x %02x %02x %02x\n",
      (unsigned int)note_on[0], (unsigned int)note_on[1],
      (unsigned int)note_on[2], (unsigned int)note_on[3]);
  xhci_bulk_out_info_t info = {0};
  console_puts("USB-MIDI Note On...\n");
  xhci_bulk_out_result_t result = xhci_downstream_bulk_out(
      device.slot_id, note_on, sizeof(note_on), &info);
  console_printf("  Result          : %u\n", (unsigned int)result);
  console_printf("  Completion code : %u\n",
      (unsigned int)info.completion_code);
  console_printf("  TRB             : %016llx\n",
      (unsigned long long)info.transfer_trb);
  if (result != XHCI_BULK_OUT_OK || info.completion_code != 1U) {
    console_puts("USB-MIDI Note On: FAILED\n");
    return;
  }
  usb_test_delay_ms(250U);
  // Never send Note Off to a different device
  // incarnation which has reused the old slot.
  usb_device_t current = {0};
  if (!usb_test_midi_active_generation(
          device.generation, device.slot_id, &current)) {
    console_puts("USB-MIDI Note On/Off: FAILED (device ownership changed)\n");
    return;
  }
  console_printf("  Note Off packet: %02x %02x %02x %02x\n",
      (unsigned int)note_off[0], (unsigned int)note_off[1],
      (unsigned int)note_off[2], (unsigned int)note_off[3]);
  console_puts("USB-MIDI Note Off...\n");
  info = (xhci_bulk_out_info_t){0};
  result = xhci_downstream_bulk_out(
      device.slot_id, note_off, sizeof(note_off), &info);
  console_printf("  Result          : %u\n", (unsigned int)result);
  console_printf("  Completion code : %u\n",
      (unsigned int)info.completion_code);
  console_printf("  TRB             : %016llx\n",
      (unsigned long long)info.transfer_trb);
  console_printf("USB-MIDI Note On/Off: %s\n", result == XHCI_BULK_OUT_OK &&
      info.completion_code == 1U ? "PASS" : "FAILED");
}











void development_midiwrap(uint32_t generation, unsigned int cable) {

  usb_device_t device = {0};
  usb_midi_config_t midi = {0};
  if (!usb_test_midi_out_select(generation, &device, &midi)) {
    console_puts("No active USB-MIDI device or invalid arguments.\n");
    return;
  }
  const uint8_t message[3] = {0xbfU, 0x66U, 0x00U};
  uint8_t packet[4] = {0};
  if (!usb_midi_out_packet( &midi, cable, 0x0bU, message, packet)) {
    console_printf("USB-MIDI cable %u unavailable "
        "(Bulk OUT jacks: %u, maximum supported: %u).\n",
        cable, (unsigned int)midi.bulk_out_jacks, USB_MIDI_MAX_CABLES);
    return;
  }
  console_printf("USB-MIDI target: generation %u, slot %u, cable %u\n",
      (unsigned int)device.generation, (unsigned int)device.slot_id, cable);
  const unsigned int transfers = 520U;
  const unsigned int ring_entries = 255U;
  const uint64_t trb_size = 16U;
  uint64_t ring_base = 0U;
  unsigned int first_index = 0U;
  unsigned int completed = 0U;
  unsigned int wraps = 0U;
  uint64_t started = timer_now_us();
  console_printf("USB-MIDI ring-wrap stress test (%u transfers)\n", transfers);
  console_puts("  WARNING: Sends real MIDI OUT messages: "
      "channel 16, CC 102.\n");
  for (unsigned int i = 0U; i < transfers; i++) {
    // A long-running diagnostic must not continue
    // against a recycled or reassigned slot.
    usb_device_t current = {0};
    if (!usb_test_midi_active_generation(
            device.generation, device.slot_id, &current)) {
      console_printf("Transfer %u: device ownership changed\n", i + 1U);
      break;
    }
    // The header retains its selected virtual
    // cable and Control Change CIN. Only the
    // controller value changes per transfer.
    packet[3] = (uint8_t)(i & 0x7fU);
    xhci_bulk_out_info_t info = {0};
    xhci_bulk_out_result_t result = xhci_downstream_bulk_out(
        device.slot_id, packet, sizeof(packet), &info);
    if (result != XHCI_BULK_OUT_OK) {
      console_printf("Transfer %u failed: %u, completion %u\n",
          i + 1U, (unsigned int)result, (unsigned int)info.completion_code);
      break;
    }
    if (info.completion_code != 1U ||
        info.event_parameter != info.transfer_trb) {
      console_printf("Transfer %u: unexpected completion\n", i + 1U);
      break;
    }
    if (i == 0U) {
      // The DMA ring occupies one aligned page.
      // Earlier transfers may have advanced it.
      ring_base = info.transfer_trb & ~((uint64_t)PAGE_SIZE - 1ULL);
      first_index = (unsigned int)
          ((info.transfer_trb - ring_base) / trb_size);
      if (first_index >= ring_entries) {
        console_puts("Invalid initial transfer TRB index\n");
        break;
      }
    }
    unsigned int absolute_index = first_index + i;
    uint64_t expected = ring_base +
        (uint64_t)(absolute_index % ring_entries) * trb_size;
    if (info.transfer_trb != expected) {
      console_printf( "Transfer %u: incorrect TRB address\n", i + 1U);
      console_printf("  Expected: %016llx\n", (unsigned long long)expected);
      console_printf("  Actual  : %016llx\n",
          (unsigned long long)info.transfer_trb);
      break;
    }
    completed++;
    if (i != 0U && absolute_index % ring_entries == 0U) {
      wraps++;
      console_printf("  Wrap %u: transfer %u, TRB %016llx\n",
          wraps, i + 1U, (unsigned long long)info.transfer_trb);
    }
    // Allow the adapter's physical DIN output
    // to keep up with the test traffic.
    usb_test_delay_ms(4U);
  }
  uint64_t elapsed = timer_now_us() - started;
  console_printf("  Completed : %u / %u\n", completed, transfers);
  console_printf("  Wraps     : %u\n", wraps);
  console_printf("  Elapsed   : %llu ms\n",
      (unsigned long long)(elapsed / 1000ULL));
  console_printf("USB-MIDI ring-wrap: %s\n",
      completed == transfers && wraps >= 2U ?  "PASS" : "FAILED");
}

