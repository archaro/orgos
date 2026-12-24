#pragma once

// Cross-owner endpoint operations used by controller service, device teardown
// and fixed development procedures. No mutable module globals are exposed.
#include "xhci_device_internal.h"

xhci_bulk_out_result_t xhci_bulk_out_start(
    uint8_t slot_id, const uint8_t *data, uint32_t length, bool diagnostic);
bool xhci_bulk_out_owner_pending(const xhci_device_t *device);
xhci_bulk_in_arm_result_t xhci_bulk_in_arm_one(
    xhci_device_t *device);
xhci_bulk_in_state_t xhci_downstream_bulk_in_status(
    xhci_device_t *device, xhci_bulk_in_info_t *result);
xhci_in_reconcile_result_t
xhci_bulk_in_quiesced_reconcile_device(xhci_device_t *device);
bool xhci_downstream_ep0_state(xhci_device_t *device, uint8_t *state);
bool xhci_bulk_out_stop_reconcile(xhci_device_t *device,
    const xhci_stop_event_state_t *stop, bool endpoint_stopped);
unsigned int xhci_bulk_in_service_completed(void);
#if ORGOS_DEVELOPMENT
void xhci_dma_diag_released(uint32_t generation, bool input);
#endif
