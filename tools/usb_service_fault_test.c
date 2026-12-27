// Real USB availability/admission/maintenance; cached topology and authority modeled.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/usb.c"
#include "../src/usb_requests.c"

static bool quiescent = true;
static uint64_t clock_us = 100;
uint64_t timer_now_us(void) { return clock_us++; }
bool el0_context_foreground_quiescent(void) { return quiescent; }
bool el0_context_get_info(unsigned int id, el0_context_info_t *info) {
  if (id) return false;
  *info = (el0_context_info_t){.instance=7,.lifetime=EL0_INSTANCE_LIVE,
    .state=EL0_CONTEXT_YIELDED};
  return true;
}
bool usb_hardware_authority_authorized(unsigned int id) { return id == 0; }
bool usb_hardware_authority_live(unsigned int id, uint64_t instance) {
  return id == 0 && instance == 7;
}
bool application_authority_authorized(application_grant_t grant,unsigned int id) {
  (void)grant;(void)id;return false;
}
bool usb_hub_get_init_info(usb_hub_init_info_t *info) {
  *info = (usb_hub_init_info_t){.result=USB_HUB_INIT_OK,.ports=USB_HUB_PORTS};
  return true;
}
bool usb_get_device_at(unsigned int index, usb_device_t *device) {
  assert(index < USB_MANAGED_DEVICE_CAPACITY);
  *device = (usb_device_t){0};return false; // Empty, attributable connections.
}
bool usb_managed_record_identity(unsigned int index, uint64_t *incarnation) {
  (void)index;(void)incarnation;assert(false);return false;
}
int main(void) {
  assert(!usb_service_available());
  usb_attempted = usb_initialised = true;
  usb_state = (usb_init_info_t){.result=USB_INIT_OK,.root_port=1,
    .slot_id=1,.address=1};
  assert(usb_service_available());
  uint64_t ids[USB_REQUEST_CAPACITY];
  for (uint32_t port = 1; port <= USB_REQUEST_CAPACITY; port++) {
    usb_request_target_t target;
    assert(usb_requests_target(port, &target) && target.available);
    usb_request_adoption_t adopted =
        usb_requests_submit(0, IPC_USB_REQUEST_HUB, &target);
    assert(adopted.admission == IPC_USB_REQUEST_ACCEPTED && adopted.id);
    ids[port - 1] = adopted.id;
  }
  // Retained completion and in-flight ownership must survive maintenance.
  records[2].info.state = IPC_USB_REQUEST_COMPLETE;
  records[2].info.outcome = IPC_USB_REQUEST_SUCCESS;
  records[2].info.acknowledged = true;
  records[3].info.state = IPC_USB_REQUEST_RUNNING;
  records[3].info.owner_entered = true;
  usb_request_info_t completed = records[2].info, running = records[3].info;

  usb_change_fail(3);
  assert(!usb_service_available());
  assert(!usb_service_failed && usb_initialised); // Existing drain gate retained.
  quiescent = false;
  usb_requests_maintenance(usb_service_available());
  assert(records[0].info.state == IPC_USB_REQUEST_QUEUED);
  quiescent = true;
  usb_requests_maintenance(usb_service_available());
  for (unsigned int i = 0; i < 2; i++) {
    usb_request_info_t info;
    assert(usb_requests_inspect(0, i + 1, ids[i], false, &info) == OBS_PRESENT);
    assert(info.state == IPC_USB_REQUEST_FAILED &&
        info.outcome == IPC_USB_REQUEST_UNAVAILABLE && info.finished_us &&
        info.requester_instance == 7 && !info.owner_entered);
  }
  assert(!memcmp(&completed, &records[2].info, sizeof(completed)));
  assert(!memcmp(&running, &records[3].info, sizeof(running)));

  usb_request_target_t target;
  assert(usb_requests_target(1, &target) && !target.available);
  usb_request_record_t retained = records[0];
  uint64_t next_id = serial;
  usb_request_adoption_t denied = usb_requests_submit(0, IPC_USB_REQUEST_HUB, &target);
  assert(denied.admission == IPC_USB_REQUEST_REJECTED && !denied.id &&
      serial == next_id && !memcmp(&retained, &records[0], sizeof(retained)));
  usb_requests_maintenance(usb_service_available());
  assert(!memcmp(&retained, &records[0], sizeof(retained)));
  usb_history_info_t changes;
  usb_history_get_info(&changes);
  assert(changes.failed &&
      changes.errors == 1 && changes.last_error_port == 3);
  puts("USB hub fault: PASS (unavailable, queued failure, denied adoption, retained owners)");
  puts("Topology, authority and in-flight state modeled; no hardware/DMA claim.");
}
