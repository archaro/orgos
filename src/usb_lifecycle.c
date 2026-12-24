#include "development_config.h"
#include <stddef.h>
#include "usb_lifecycle.h"
#include "usb.h"
#include "usb_topology.h"
#include "usb_enumerate.h"
#include "xhci.h"
#include "xhci_transfer.h"

// Lifecycle executors for the four downstream ports of the
// internal USB 2.0 hub, with their round-robin cursor.
// Independent executors may be armed together, but only one
// hardware operation is dispatched per foreground pass.
#define USB_LIFECYCLE_RUN_CAPACITY USB_HUB_PORTS
typedef struct {
  usb_lifecycle_run_info_t runs[USB_LIFECYCLE_RUN_CAPACITY];
  unsigned int next_index;
} usb_lifecycle_scheduler_t;

static usb_lifecycle_scheduler_t lifecycle_scheduler;


static usb_lifecycle_run_info_t *usb_lifecycle_by_generation(
    uint32_t generation) {

  if (generation == 0U)
    return NULL;

  usb_lifecycle_run_info_t *found = NULL;
  for (unsigned int i = 0U; i < USB_LIFECYCLE_RUN_CAPACITY; i++) {
    usb_lifecycle_run_info_t *run = &lifecycle_scheduler.runs[i];
    if (run->state == USB_LIFECYCLE_RUN_DISARMED ||
        run->generation != generation)
      continue;

    // A device incarnation must never have two
    // lifecycle executors claiming ownership.
    if (found)
      return NULL;

    found = run;
  }

  return found;
}

static bool usb_lifecycle_any_armed(void) {
  for (unsigned int i = 0U; i < USB_LIFECYCLE_RUN_CAPACITY; i++) {
    if (lifecycle_scheduler.runs[i].state == USB_LIFECYCLE_RUN_ARMED)
      return true;
  }

  return false;
}

static bool usb_lifecycle_any_failed(void) {
  for (unsigned int i = 0U; i < USB_LIFECYCLE_RUN_CAPACITY; i++) {
    if (lifecycle_scheduler.runs[i].state == USB_LIFECYCLE_RUN_FAILED)
      return true;
  }

  return false;
}

static usb_lifecycle_run_info_t *usb_lifecycle_select_for_arm(
    uint32_t generation, uint8_t slot_id) {

  if (generation == 0U || slot_id == 0U)
    return NULL;

  // No generation may own two lifecycle executors.
  // An armed or failed executor must also retain
  // exclusive ownership of its original slot.
  for (unsigned int i = 0U; i < USB_LIFECYCLE_RUN_CAPACITY; i++) {

    usb_lifecycle_run_info_t *run = &lifecycle_scheduler.runs[i];
    if (run->state != USB_LIFECYCLE_RUN_DISARMED &&
        run->generation == generation)
      return NULL;

    if ((run->state == USB_LIFECYCLE_RUN_ARMED ||
         run->state == USB_LIFECYCLE_RUN_FAILED) && run->slot_id == slot_id)
      return NULL;
  }

  usb_lifecycle_run_info_t *oldest_complete = NULL;

  for (unsigned int i = 0U; i < USB_LIFECYCLE_RUN_CAPACITY; i++) {

    usb_lifecycle_run_info_t *run = &lifecycle_scheduler.runs[i];
    // Preserve completed history where possible.
    if (run->state == USB_LIFECYCLE_RUN_DISARMED)
      return run;

    if (run->state == USB_LIFECYCLE_RUN_COMPLETE &&
        (!oldest_complete || run->generation < oldest_complete->generation))
      oldest_complete = run;
  }

  // Never reuse an armed or failed record.
  return oldest_complete;
}


static usb_lifecycle_action_t usb_lifecycle_transfer_action(
    const xhci_downstream_transfer_state_t *state) {

  if (!state || state->ep0_active || state->ep0_uncertain)
    return USB_LIFECYCLE_BLOCKED;

  if (state->bulk_out_active) {
    if (state->bulk_out_waiter_pending && state->endpoint_states_valid &&
        state->bulk_out_ep_state == 1U)
      return USB_LIFECYCLE_STOP_OUT;

    return USB_LIFECYCLE_BLOCKED;
  }

  if (state->bulk_in_pending) {
    if (!state->bulk_in_started || state->active_waiters != 1U)
      return USB_LIFECYCLE_BLOCKED;

    if (state->bulk_in_completed)
      return USB_LIFECYCLE_RECONCILE_IN;

    if (state->endpoint_states_valid && state->bulk_in_ep_state == 1U)
      return USB_LIFECYCLE_STOP_IN;

    return USB_LIFECYCLE_BLOCKED;
  }

  return state->active_waiters == 0U ?
      USB_LIFECYCLE_DISABLE : USB_LIFECYCLE_BLOCKED;
}

static bool usb_lifecycle_inspect_record(const usb_device_t *device,
    const usb_lifecycle_run_info_t *run, bool enumeration_attempted,
    usb_lifecycle_info_t *info) {

  if (!device || !info)
    return false;

  *info = (usb_lifecycle_info_t){0};
  info->generation = device->generation;
  info->slot_id = device->slot_id;

  // Detachment clears the USB device's slot ID,
  // but the lifecycle executor retains the
  // original hardware identity for recycling.
  uint8_t inspection_slot = device->slot_id;
  if (device->state == USB_DEVICE_DETACHED &&
      run && run->state == USB_LIFECYCLE_RUN_ARMED &&
      run->generation == device->generation && run->slot_id != 0U)
    inspection_slot = run->slot_id;

  // Inspect the original xHCI slot even after
  // the public USB slot identity is cleared.
  info->quiesced = xhci_downstream_is_quiesced(inspection_slot);
  info->slot_disabled = xhci_downstream_is_slot_disabled(inspection_slot);
  info->cleaned = xhci_downstream_is_cleaned(inspection_slot);

  if (device->state == USB_DEVICE_ACTIVE)
    return true;

  if (device->state == USB_DEVICE_DETACHED) {
    xhci_connection_ownership_t ownership = XHCI_CONNECTION_UNCERTAIN;
    // Determine whether the selected physical
    // connection still owns an xHCI context.
    if (!xhci_downstream_connection_ownership( device->root_port,
        device->parent_slot, device->parent_port, &ownership)) {
      info->next = USB_LIFECYCLE_BLOCKED;
      return true;
    }

    // Ambiguous ownership must never authorise
    // recycling or rearm.
    if (ownership == XHCI_CONNECTION_UNCERTAIN) {
      info->next = USB_LIFECYCLE_BLOCKED;
      return true;
    }

    if (ownership == XHCI_CONNECTION_OWNED) {
      // The context remains allocated.
      // Only its original executor may recycle it,
      // after the complete teardown sequence.
      if (run && run->state == USB_LIFECYCLE_RUN_ARMED &&
          run->generation == device->generation && run->slot_id != 0U &&
          device->slot_id == 0U && info->quiesced &&
          info->slot_disabled && info->cleaned) {
        info->next = USB_LIFECYCLE_RECYCLE;
      } else {
        info->next = USB_LIFECYCLE_BLOCKED;
      }

      return true;
    }

    // The selected connection is now unowned.
    // An unrelated device may still own another
    // downstream controller context.
    if (!enumeration_attempted)
      return true;

    // An unowned connection alone is insufficient.
    // The original executor must have successfully
    // recycled its retained hardware slot.
    if (!run || run->state != USB_LIFECYCLE_RUN_ARMED ||
        run->generation != device->generation || run->slot_id == 0U ||
        device->slot_id != 0U || run->last_action != USB_LIFECYCLE_RECYCLE ||
        !run->last_succeeded ||
        run->last_result != (uint32_t)XHCI_RECYCLE_OK) {
      info->next = USB_LIFECYCLE_BLOCKED;
      return true;
    }

    info->next = USB_LIFECYCLE_REARM;
    return true;
  }

  if (device->state != USB_DEVICE_DISCONNECTING ||
      !info->quiesced || !usb_service_available()) {
    info->next = USB_LIFECYCLE_BLOCKED;
    return true;
  }

  if (info->cleaned) {
    info->next = USB_LIFECYCLE_DETACH;
    return true;
  }

  xhci_downstream_transfer_state_t transfers = {0};
  if (!xhci_downstream_transfer_state(device->slot_id, &transfers)) {
    info->next = USB_LIFECYCLE_BLOCKED;
    return true;
  }

  info->waiters = transfers.active_waiters;
  info->in_started = transfers.bulk_in_started;
  info->in_pending = transfers.bulk_in_pending;
  info->in_completed = transfers.bulk_in_completed;
  if (info->slot_disabled) {
    if (transfers.active_waiters != 0U || transfers.bulk_in_pending) {
      info->next = USB_LIFECYCLE_BLOCKED;
    } else if (transfers.bulk_in_started) {
      info->next = USB_LIFECYCLE_RETIRE_IN;
    } else {
      info->next = USB_LIFECYCLE_CLEANUP;
    }
    return true;
  }

  info->next = usb_lifecycle_transfer_action(&transfers);

  return true;
}

bool usb_lifecycle_inspect_generation(
    uint32_t generation, usb_lifecycle_info_t *info) {

  if (!info)
    return false;

  *info = (usb_lifecycle_info_t){0};
  usb_device_t device = {0};
  // Unknown or ambiguous generations are not
  // permission to select another device.
  if (!usb_get_device_by_generation(generation, &device))
    return false;

  usb_enum_info_t enumeration = {0};
  bool attempted = usb_get_enumeration_generation( generation, &enumeration);

  usb_lifecycle_run_info_t *run = usb_lifecycle_by_generation(generation);

  return usb_lifecycle_inspect_record( &device, run, attempted, info);
}

bool usb_lifecycle_get_run_info_generation(
    uint32_t generation, usb_lifecycle_run_info_t *info) {

  if (!info)
    return false;

  *info = (usb_lifecycle_run_info_t){0};
  usb_lifecycle_run_info_t *run = usb_lifecycle_by_generation(generation);
  if (!run)
    return false;

  *info = *run;
  return true;
}

bool usb_lifecycle_arm_generation(uint32_t generation) {
  usb_change_stats_t changes;
  if (!usb_service_available() || !usb_change_get_stats(&changes) ||
      changes.failed || generation == 0U)
    return false;

  usb_device_t device = {0};
  // The requested generation must identify
  // exactly one managed USB device.
  if (!usb_get_device_by_generation(generation, &device))
    return false;

  if (device.slot_id == 0U || (device.state != USB_DEVICE_ACTIVE &&
       device.state != USB_DEVICE_DISCONNECTING))
    return false;

  // Confirm that the hardware slot is uniquely
  // associated with the selected incarnation.
  usb_device_t slot_owner = {0};
  if (!usb_get_device_by_slot(device.slot_id, &slot_owner) ||
      slot_owner.generation != generation ||
      slot_owner.root_port != device.root_port ||
      slot_owner.parent_slot != device.parent_slot ||
      slot_owner.parent_port != device.parent_port)
    return false;

  // The physical connection must also resolve
  // uniquely to the same device incarnation.
  usb_device_t connection_owner = {0};
  if (!usb_get_device_by_connection(device.root_port,
      device.parent_slot, device.parent_port, &connection_owner))
    return false;

  if (connection_owner.generation != generation ||
      connection_owner.slot_id != device.slot_id)
    return false;

  // Independent lifecycle admission must not
  // override a controller-wide hardware fault.
  // Other devices may legitimately have active
  // Bulk IN waiters at this point.
  xhci_resource_info_t resources = {0};
  if (!xhci_resource_get_info(&resources) ||
      !resources.controller_running || resources.command_outstanding ||
      resources.command_ring_failed || resources.dispatch_failed ||
      resources.orphan_waiters != 0U)
    return false;

  usb_lifecycle_run_info_t *run =
      usb_lifecycle_select_for_arm(generation, device.slot_id);
  if (!run)
    return false;

  // The selected lifecycle record now owns
  // this specific device incarnation.
  *run = (usb_lifecycle_run_info_t){
    .state = USB_LIFECYCLE_RUN_ARMED,
    .generation = generation,
    .observed_generation = generation,
    .slot_id = device.slot_id
  };

  return true;
}

void usb_lifecycle_auto_arm(void) {
  // Arm at most one new device incarnation per
  // foreground service pass.
  //
  // Other generations may already have armed
  // executors. Their hardware commands remain
  // serialised by usb_lifecycle_service().
  for (unsigned int i = 0U; i < USB_MANAGED_DEVICE_CAPACITY; i++) {
    usb_device_t device = {0};
    if (!usb_get_device_at(i, &device))
      continue;

    // Pre-generation enumeration failures
    // cannot be handled by this lifecycle path.
    if (device.generation == 0U || device.state != USB_DEVICE_DISCONNECTING ||
        device.slot_id == 0U)
      continue;

    // Automatic teardown requires an explicitly
    // quiesced hardware slot.
    if (!xhci_downstream_is_quiesced(device.slot_id))
      continue;

    // Only a successfully enumerated incarnation
    // may enter automatic lifecycle teardown.
    //
    // Failed enumeration continues to use the
    // separately controlled recovery path.
    usb_enum_info_t enumeration = {0};
    if (!usb_get_enumeration_generation(device.generation, &enumeration))
      continue;

    if (enumeration.result != USB_ENUM_OK ||
        enumeration.slot_id != device.slot_id)
      continue;

    // Never create a second executor for the
    // same device incarnation.
    if (usb_lifecycle_by_generation(device.generation))
      continue;

    // Arming performs the final generation,
    // slot, connection and allocation checks.
    if (usb_lifecycle_arm_generation(device.generation))
      return;
  }
}

static void usb_lifecycle_fail_run(
    usb_lifecycle_run_info_t *run, usb_lifecycle_fault_t fault) {

  if (!run || run->state != USB_LIFECYCLE_RUN_ARMED)
    return;

  run->fault = fault;
  run->state = USB_LIFECYCLE_RUN_FAILED;
  run->last_succeeded = false;
}

void usb_lifecycle_fail(usb_lifecycle_fault_t fault) {
  // Controller-wide failures invalidate every
  // currently armed lifecycle executor.
  //
  // Preserve completed and previously failed
  // records without modifying their history.
  for (unsigned int i = 0U; i < USB_LIFECYCLE_RUN_CAPACITY; i++) {
    usb_lifecycle_fail_run(&lifecycle_scheduler.runs[i], fault);
  }
}

static uint32_t usb_lifecycle_service_run(usb_lifecycle_run_info_t *run) {
  if (!run || run->state != USB_LIFECYCLE_RUN_ARMED)
    return 0U;

  // The selected executor must be the unique
  // owner of its device incarnation.
  if (run->generation == 0U || run->slot_id == 0U ||
      usb_lifecycle_by_generation(run->generation) != run) {
    usb_lifecycle_fail_run(run, USB_LIFECYCLE_FAULT_GENERATION);
    return 0U;
  }

  usb_lifecycle_info_t info = {0};
  if (!usb_lifecycle_inspect_generation(run->generation, &info)) {
    usb_lifecycle_fail_run(run, USB_LIFECYCLE_FAULT_INSPECTION);
    return 0U;
  }

  run->observed_generation = info.generation;
  if (info.generation != run->generation) {
    usb_lifecycle_fail_run(run, USB_LIFECYCLE_FAULT_GENERATION);
    return 0U;
  }

  // All slot-specific teardown operations must
  // target the slot originally owned by this
  // lifecycle executor.
  if ((info.next == USB_LIFECYCLE_RECONCILE_IN ||
       info.next == USB_LIFECYCLE_STOP_IN ||
       info.next == USB_LIFECYCLE_DISABLE ||
       info.next == USB_LIFECYCLE_RETIRE_IN ||
       info.next == USB_LIFECYCLE_STOP_OUT ||
       info.next == USB_LIFECYCLE_CLEANUP) &&
      (info.slot_id == 0U || info.slot_id != run->slot_id)) {
    usb_lifecycle_fail_run(run, USB_LIFECYCLE_FAULT_BLOCKED);
    return 0U;
  }

  // Recycling occurs after USB detachment has
  // cleared the public device record's slot ID.
  //
  // The lifecycle executor must still retain
  // the original hardware slot identity.
  if (info.next == USB_LIFECYCLE_RECYCLE && (info.slot_id != 0U ||
       run->slot_id == 0U || !info.quiesced ||
       !info.slot_disabled || !info.cleaned)) {
    usb_lifecycle_fail_run(run, USB_LIFECYCLE_FAULT_BLOCKED);
    return 0U;
  }

  // No teardown is needed while the device
  // remains active.
  if (info.next == USB_LIFECYCLE_IDLE)
    return 0U;

  run->last_action = info.next;
  run->last_succeeded = false;
  run->last_result = 0U;
  run->command_result = 0U;
  run->completion_code = 0U;
  bool succeeded = false;

  switch (info.next) {
    case USB_LIFECYCLE_RECONCILE_IN: {
      xhci_in_reconcile_result_t result =
          xhci_bulk_in_quiesced_reconcile(run->slot_id);
      run->last_result = (uint32_t)result;
      succeeded = result == XHCI_IN_RECONCILE_OK ||
          result == XHCI_IN_RECONCILE_RESOLVED;
      break;
    }
    case USB_LIFECYCLE_STOP_OUT: {
      xhci_stop_info_t result = {0};
      xhci_stop_result_t status =
          xhci_downstream_stop_bulk_out(run->slot_id, &result);
      run->last_result = (uint32_t)status;
      run->command_result = (uint8_t)result.command_result;
      run->completion_code = result.completion_code;
      succeeded = status == XHCI_STOP_OK;
      break;
    }
    case USB_LIFECYCLE_STOP_IN: {
      xhci_stop_info_t result = {0};
      xhci_stop_result_t status =
          xhci_downstream_stop_bulk_in(run->slot_id, &result);
      run->last_result = (uint32_t)status;
      run->command_result = (uint8_t)result.command_result;
      run->completion_code = result.completion_code;
      succeeded = status == XHCI_STOP_OK;
      break;
    }
    case USB_LIFECYCLE_DISABLE: {
      xhci_disable_info_t result = {0};
      xhci_disable_result_t status =
          xhci_downstream_disable(run->slot_id, &result);
      run->last_result = (uint32_t)status;
      run->command_result = (uint8_t)result.command_result;
      run->completion_code = result.completion_code;
      succeeded = status == XHCI_DISABLE_OK;
      break;
    }
    case USB_LIFECYCLE_RETIRE_IN: {
      xhci_bulk_in_retire_result_t status =
          xhci_bulk_in_stream_retire(run->slot_id);
      run->last_result = (uint32_t)status;
      succeeded = status == XHCI_BULK_IN_RETIRE_OK;
      break;
    }
    case USB_LIFECYCLE_CLEANUP: {
      xhci_cleanup_info_t result = {0};
      xhci_cleanup_result_t status =
          xhci_downstream_cleanup(run->slot_id, &result);
      run->last_result = (uint32_t)status;
      succeeded = status == XHCI_CLEANUP_OK;
      break;
    }
    case USB_LIFECYCLE_DETACH: {
      succeeded = usb_device_finalize_disconnect_generation(
          run->generation, run->slot_id);
      run->last_result = succeeded ? 0U : 1U;
      break;
    }
    case USB_LIFECYCLE_RECYCLE: {
      xhci_recycle_result_t status =
          xhci_downstream_recycle(run->slot_id);
      run->last_result = (uint32_t)status;
      succeeded = status == XHCI_RECYCLE_OK;
      break;
    }
    case USB_LIFECYCLE_REARM: {
      succeeded = usb_enumeration_rearm_generation(run->generation);
      run->last_result = succeeded ? 0U : 1U;
      break;
    }
    default: {
      // A blocked or unsupported state is not
      // permission to guess the next operation.
      usb_lifecycle_fail_run(run, USB_LIFECYCLE_FAULT_BLOCKED);
      return 0U;
    }
  }

  run->steps++;
  run->last_succeeded = succeeded;
  if (!succeeded) {
    usb_lifecycle_fail_run(run, USB_LIFECYCLE_FAULT_OPERATION);
    return 0U;
  }

  if (info.next == USB_LIFECYCLE_REARM) {
    run->state = USB_LIFECYCLE_RUN_COMPLETE;

    // Report retirement to the foreground policy owner.
    return run->generation;
  }
  return 0U;
}

#if ORGOS_DEVELOPMENT
bool usb_lifecycle_disable_fault_selftest(void) {
  usb_lifecycle_run_info_t run = {
    .state = USB_LIFECYCLE_RUN_ARMED,
    .generation = 7U,
    .observed_generation = 7U,
    .slot_id = 2U,
    .steps = 3U,
    .last_action = USB_LIFECYCLE_DISABLE,
    .last_result = XHCI_DISABLE_COMMAND_FAILED,
    .last_succeeded = true
  };

  // Simulate a failed or uncertain Disable Slot
  // result from the lifecycle executor.
  usb_lifecycle_fail_run(&run, USB_LIFECYCLE_FAULT_OPERATION);

  if (run.state != USB_LIFECYCLE_RUN_FAILED ||
      run.fault != USB_LIFECYCLE_FAULT_OPERATION ||
      run.last_succeeded || run.last_action != USB_LIFECYCLE_DISABLE ||
      run.last_result != XHCI_DISABLE_COMMAND_FAILED)
    return false;

  // A failed executor must not enter another
  // lifecycle operation on a later service pass.
  // The function returns before hardware access.
  usb_lifecycle_service_run(&run);

  if (run.state != USB_LIFECYCLE_RUN_FAILED || run.steps != 3U ||
      run.slot_id != 2U || run.generation != 7U ||
      run.last_action != USB_LIFECYCLE_DISABLE)
    return false;

  // A completed executor must not be changed by
  // failure propagation from another operation.
  usb_lifecycle_run_info_t complete = {
    .state = USB_LIFECYCLE_RUN_COMPLETE,
    .generation = 6U
  };

  usb_lifecycle_fail_run(&complete, USB_LIFECYCLE_FAULT_OPERATION);

  return complete.state == USB_LIFECYCLE_RUN_COMPLETE &&
      complete.generation == 6U && complete.fault == USB_LIFECYCLE_FAULT_NONE;
}
#endif

uint32_t usb_lifecycle_service(void) {
  // Visit armed executors in round-robin order.
  //
  // The scheduler dispatches at most one run
  // per foreground service pass. xHCI lifecycle
  // commands therefore remain serialised.
  for (unsigned int scanned = 0U;
      scanned < USB_LIFECYCLE_RUN_CAPACITY; scanned++) {

    unsigned int index =
        (lifecycle_scheduler.next_index + scanned) % USB_LIFECYCLE_RUN_CAPACITY;
    usb_lifecycle_run_info_t *run = &lifecycle_scheduler.runs[index];
    if (run->state != USB_LIFECYCLE_RUN_ARMED)
      continue;

    // Start the next scheduling pass after the
    // selected executor, even if this operation
    // completes or fails.
    lifecycle_scheduler.next_index = (index + 1U) % USB_LIFECYCLE_RUN_CAPACITY;

    return usb_lifecycle_service_run(run);
  }
  return 0U;
}


#if ORGOS_DEVELOPMENT
bool usb_lifecycle_fault_selftest(void) {
  xhci_downstream_transfer_state_t state = {0};

  // No outstanding transfers or waiters.
  if (usb_lifecycle_transfer_action(&state) != USB_LIFECYCLE_DISABLE)
    return false;

  // A waiter without a resolvable operation.
  state.active_waiters = 1U;

  if (usb_lifecycle_transfer_action(&state) != USB_LIFECYCLE_BLOCKED)
    return false;

  // A valid pending Bulk OUT transfer.
  state.bulk_out_active = true;
  state.bulk_out_waiter_pending = true;
  state.endpoint_states_valid = true;
  state.bulk_out_ep_state = 1U;

  if (usb_lifecycle_transfer_action(&state) != USB_LIFECYCLE_STOP_OUT)
    return false;

  // Missing ownership must prohibit stopping.
  state.bulk_out_waiter_pending = false;

  if (usb_lifecycle_transfer_action(&state) != USB_LIFECYCLE_BLOCKED)
    return false;

  state.bulk_out_waiter_pending = true;

  // The endpoint must be Running before STOP_OUT.
  state.bulk_out_ep_state = 3U;

  if (usb_lifecycle_transfer_action(&state) != USB_LIFECYCLE_BLOCKED)
    return false;

  state.bulk_out_ep_state = 1U;

  // An unresolved EP0 takes precedence over
  // otherwise eligible Bulk OUT cancellation.
  state.ep0_uncertain = true;

  if (usb_lifecycle_transfer_action(&state) != USB_LIFECYCLE_BLOCKED)
    return false;

  state.ep0_uncertain = false;

  // Bulk OUT has now been reconciled. Bulk IN
  // remains pending on the same device.
  state.bulk_out_active = false;
  state.bulk_out_waiter_pending = false;
  state.bulk_in_started = true;
  state.bulk_in_pending = true;
  state.bulk_in_completed = true;
  state.bulk_in_ep_state = 1U;

  if (usb_lifecycle_transfer_action(&state) != USB_LIFECYCLE_RECONCILE_IN)
    return false;

  // An incomplete Bulk IN requires Stop Endpoint.
  state.bulk_in_completed = false;

  if (usb_lifecycle_transfer_action(&state) != USB_LIFECYCLE_STOP_IN)
    return false;

  // Unexpected additional waiters prohibit it.
  state.active_waiters = 2U;

  if (usb_lifecycle_transfer_action(&state) != USB_LIFECYCLE_BLOCKED)
    return false;

  // The receiver's endpoint must also be Running.
  state.active_waiters = 1U;
  state.bulk_in_ep_state = 3U;

  if (usb_lifecycle_transfer_action(&state) != USB_LIFECYCLE_BLOCKED)
    return false;

  // All transfer ownership has been resolved.
  state.bulk_in_pending = false;
  state.bulk_in_started = false;
  state.active_waiters = 0U;

  if (usb_lifecycle_transfer_action(&state) != USB_LIFECYCLE_DISABLE)
    return false;

  return true;
}
#endif


bool usb_lifecycle_blocks_enumeration(void) {
  return usb_lifecycle_any_armed() || usb_lifecycle_any_failed();
}
