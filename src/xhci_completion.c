#include "development_config.h"
#include <stddef.h>
#include "page.h"
#include "xhci_completion.h"

_Static_assert(XHCI_EVENT_WAITERS > XHCI_COMMAND_WAITER_RESERVE,
    "xHCI waiter pool must accommodate commands");
static xhci_event_waiter_t event_waiters[XHCI_EVENT_WAITERS];
// Lifetime waiter-allocation diagnostics.
static unsigned int waiter_high_water;
static uint32_t waiter_capacity_rejections;
static uint32_t waiter_duplicate_rejections;
static uint32_t waiter_invalid_rejections;


bool xhci_stopped_code(uint8_t code) {
  return code == XHCI_COMPLETION_STOPPED ||
      code == XHCI_COMPLETION_STOPPED_LENGTH_INVALID ||
      code == XHCI_COMPLETION_STOPPED_SHORT_PACKET;
}

bool xhci_waiter_matches(const xhci_event_waiter_t *waiter,
    const xhci_event_t *event, uint8_t endpoint_id) {
  if (!waiter || !event || !waiter->active || waiter->type != event->type)
    return false;

  if (event->type == XHCI_TRB_TRANSFER_EVENT) {
    if (waiter->slot_id != event->slot_id ||
        waiter->endpoint_id != endpoint_id)
      return false;
  }

  // Normal completion: match the registered TRB.
  if (event->parameter == waiter->trb_address)
    return true;

  // Only EP0 control transfers may report errors
  // against an earlier TRB in their registered TD.
  if (event->type != XHCI_TRB_TRANSFER_EVENT || endpoint_id != 1U ||
      event->completion_code == XHCI_COMPLETION_SUCCESS ||
      waiter->td_start == 0U)
    return false;

  if (event->parameter < waiter->td_start ||
      event->parameter >= waiter->trb_address)
    return false;

  uint64_t offset = event->parameter - waiter->td_start;

  // A control TD has either a Setup and Status TRB,
  // or a Setup, Data and Status TRB.
  return offset <= sizeof(xhci_trb_t) && (offset % sizeof(xhci_trb_t)) == 0U;
}

bool xhci_ep0_late_reconcile(xhci_ep0_completion_t *owner,
    xhci_event_waiter_t *waiter) {

  if (!owner || !waiter || !owner->uncertain || owner->waiter != waiter ||
      !waiter->active || !waiter->completed ||
      waiter->type != XHCI_TRB_TRANSFER_EVENT || waiter->endpoint_id != 1U ||
      waiter->event.type != XHCI_TRB_TRANSFER_EVENT ||
      waiter->event.slot_id != waiter->slot_id ||
      waiter->event.completion_code == 0U)
    return false;

  // The event dispatcher has already matched
  // the original slot, endpoint and TD.
  //
  // The late completion resolves hardware
  // ownership, not the failed caller operation.
  owner->completion_seen = true;
  owner->completion_code = waiter->event.completion_code;
  owner->uncertain = false;
  owner->late_completions++;

  owner->waiter = NULL;
  xhci_waiter_release(waiter);

  return true;
}

#if ORGOS_DEVELOPMENT
bool xhci_ep0_late_selftest(void) {
  // Test both a late success and a late error.
  for (unsigned int scenario = 0U; scenario < 2U; scenario++) {
    uint8_t code = scenario == 0U ?  XHCI_COMPLETION_SUCCESS : 6U;

    xhci_event_waiter_t waiter = {
      .active = true,
      .type = XHCI_TRB_TRANSFER_EVENT,
      .slot_id = 2U,
      .endpoint_id = 1U,
      .trb_address = 0x1000ULL
    };

    xhci_ep0_completion_t owner = {
      .submitted = true,
      .uncertain = true,
      .waiter = &waiter
    };

    // A timeout alone cannot release ownership.
    if (xhci_ep0_late_reconcile(&owner, &waiter))
      return false;

    if (!owner.uncertain || owner.waiter != &waiter || !waiter.active)
      return false;

    // Another waiter must not inherit this owner.
    xhci_event_waiter_t wrong = waiter;
    wrong.completed = true;
    wrong.event = (xhci_event_t){
      .type = XHCI_TRB_TRANSFER_EVENT,
      .slot_id = 2U,
      .completion_code = code
    };

    if (xhci_ep0_late_reconcile(&owner, &wrong))
      return false;

    // Even the correct waiter needs a matching
    // slot identity in its delivered event.
    waiter.completed = true;
    waiter.event = (xhci_event_t){
      .type = XHCI_TRB_TRANSFER_EVENT,
      .slot_id = 3U,
      .completion_code = code
    };

    if (xhci_ep0_late_reconcile(&owner, &waiter))
      return false;

    // Deliver the definitive completion.
    waiter.event.slot_id = 2U;

    if (!xhci_ep0_late_reconcile(&owner, &waiter))
      return false;

    if (!owner.completion_seen || owner.completion_code != code ||
        owner.uncertain || owner.waiter || owner.late_completions != 1U ||
        waiter.active)
      return false;

    // Reconciliation is exactly once.
    if (xhci_ep0_late_reconcile(&owner, &waiter))
      return false;
  }

  return true;
}
#endif

#if ORGOS_DEVELOPMENT
bool xhci_ep0_match_selftest(void) {
  const uint64_t first = 0x1000ULL;
  const uint64_t data = first + sizeof(xhci_trb_t);
  const uint64_t status = data + sizeof(xhci_trb_t);

  xhci_event_waiter_t waiter = {
    .active = true,
    .type = XHCI_TRB_TRANSFER_EVENT,
    .slot_id = 2U,
    .endpoint_id = 1U,
    .trb_address = status,
    .td_start = first
  };

  xhci_event_t event = {
    .type = XHCI_TRB_TRANSFER_EVENT,
    .slot_id = 2U,
    .parameter = status,
    .completion_code = XHCI_COMPLETION_SUCCESS
  };

  // Successful Status Stage.
  if (!xhci_waiter_matches(&waiter, &event, 1U))
    return false;

  // Error against the Setup Stage.
  event.parameter = first;
  event.completion_code = 6U;
  if (!xhci_waiter_matches(&waiter, &event, 1U))
    return false;

  // Error against the Data Stage.
  event.parameter = data;
  if (!xhci_waiter_matches(&waiter, &event, 1U))
    return false;

  // Success against an earlier TRB is not accepted.
  event.completion_code = XHCI_COMPLETION_SUCCESS;
  if (xhci_waiter_matches(&waiter, &event, 1U))
    return false;

  // An address outside the TD is not accepted.
  event.parameter = first - sizeof(xhci_trb_t);
  event.completion_code = 6U;
  if (xhci_waiter_matches(&waiter, &event, 1U))
    return false;

  // Nor is an unaligned address.
  event.parameter = first + 1U;
  if (xhci_waiter_matches(&waiter, &event, 1U))
    return false;

  // Slot and endpoint ownership must still match.
  event.parameter = first;
  event.slot_id = 3U;
  if (xhci_waiter_matches(&waiter, &event, 1U))
    return false;

  event.slot_id = 2U;
  if (xhci_waiter_matches(&waiter, &event, 2U))
    return false;

  // No TD extent means exact matching only.
  waiter.td_start = 0U;
  if (xhci_waiter_matches(&waiter, &event, 1U))
    return false;

  // Command completions retain exact matching.
  waiter.type = XHCI_TRB_COMMAND_EVENT;
  waiter.trb_address = status;
  event.type = XHCI_TRB_COMMAND_EVENT;

  if (xhci_waiter_matches(&waiter, &event, 0U))
    return false;

  event.parameter = status;
  if (!xhci_waiter_matches(&waiter, &event, 0U))
    return false;

  return true;
}
#endif

xhci_event_waiter_t *xhci_completion_register(uint8_t type,
    uint8_t slot_id, uint8_t endpoint_id, uint64_t trb_address) {

  if (trb_address == 0U) {
    waiter_invalid_rejections++;
    return NULL;
  }

  // Command completions belong to the controller
  // command ring, not a device endpoint.
  if (type == XHCI_TRB_COMMAND_EVENT) {
    if (slot_id != 0U || endpoint_id != 0U) {
      waiter_invalid_rejections++;
      return NULL;
    }
  } else if (type == XHCI_TRB_TRANSFER_EVENT) {
    // A transfer completion must be attributable
    // to exactly one existing hardware slot.
    if (endpoint_id == 0U || slot_id == 0U) {
      waiter_invalid_rejections++;
      return NULL;
    }
  } else {
    waiter_invalid_rejections++;
    return NULL;
  }

  unsigned int active = 0U;

  // Never create two completion owners for
  // the same event identity.
  for (unsigned int i = 0U; i < XHCI_EVENT_WAITERS; i++) {
    const xhci_event_waiter_t *waiter = &event_waiters[i];

    if (!waiter->active)
      continue;

    active++;

    if (waiter->type == type && waiter->slot_id == slot_id &&
        waiter->endpoint_id == endpoint_id &&
        waiter->trb_address == trb_address) {
      waiter_duplicate_rejections++;
      return NULL;
    }
  }

  // Leave at least one waiter available for
  // the controller's synchronous command ring.
  //
  // This restriction applies to transfers only;
  // an actual command may consume the reserve.
  if (type == XHCI_TRB_TRANSFER_EVENT &&
      active >= XHCI_EVENT_WAITERS - XHCI_COMMAND_WAITER_RESERVE) {
    waiter_capacity_rejections++;
    return NULL;
  }

  for (unsigned int i = 0U; i < XHCI_EVENT_WAITERS; i++) {
    xhci_event_waiter_t *waiter = &event_waiters[i];

    if (waiter->active)
      continue;

    *waiter = (xhci_event_waiter_t){
      .active = true,
      .type = type,
      .slot_id = slot_id,
      .endpoint_id = endpoint_id,
      .trb_address = trb_address
    };

    if (active + 1U > waiter_high_water)
      waiter_high_water = active + 1U;

    return waiter;
  }

  // Even a controller command cannot proceed
  // if no waiter entry remains.
  waiter_capacity_rejections++;
  return NULL;
}

bool xhci_stop_event_record(xhci_stop_event_state_t *stop,
    const xhci_event_t *event, uint8_t endpoint_id) {

  if (!stop || !event || !stop->armed || stop->received ||
      event->type != XHCI_TRB_TRANSFER_EVENT ||
      event->slot_id != stop->slot_id || endpoint_id != stop->endpoint_id ||
      !xhci_stopped_code(event->completion_code))
    return false;

  stop->received = true;
  stop->completion_code = event->completion_code;
  stop->trb_address = event->parameter;

  return true;
}

xhci_route_result_t xhci_completion_route(const xhci_event_t *event,
    const xhci_route_target_t *target, xhci_event_waiter_t *waiters,
    unsigned int count) {

  if (!event || !waiters || (event->type != XHCI_TRB_COMMAND_EVENT &&
       event->type != XHCI_TRB_TRANSFER_EVENT))
    return XHCI_ROUTE_INVALID;

  if (target && (event->type != XHCI_TRB_TRANSFER_EVENT ||
      target->slot_id != event->slot_id))
    return XHCI_ROUTE_INVALID;

  uint8_t endpoint_id = 0U;
  xhci_stop_event_state_t *stop = NULL;
  const xhci_completion_ring_t *ring = NULL;

  if (event->type == XHCI_TRB_TRANSFER_EVENT) {
    endpoint_id = (uint8_t)((event->control >> 16) & 0x1fU);

    if (target && endpoint_id == XHCI_BULK_IN_DCI) {
      stop = target->stop_in;
      ring = &target->in_ring;

    } else if (target && endpoint_id == XHCI_BULK_OUT_DCI) {

      stop = target->stop_out;
      ring = &target->out_ring;
    }
  }

  // First try to deliver to an existing transfer
  // or command owner. Matching is independent of
  // whether the endpoint is being stopped.
  for (unsigned int i = 0U; i < count; i++) {
    xhci_event_waiter_t *waiter = &waiters[i];

    if (!xhci_waiter_matches(waiter, event, endpoint_id))
      continue;

    if (waiter->completed)
      return XHCI_ROUTE_DUPLICATE;

    waiter->event = *event;
    waiter->completed = true;

    // A stopped event may match the pending TD.
    // Record it without yet releasing its waiter.
    if (stop)
      xhci_stop_event_record(stop, event, endpoint_id);

    // A timed-out EP0 request retains the waiter.
    // A matching late event resolves that owner.
    if (target && target->ep0 && endpoint_id == 1U && target->ep0->uncertain &&
        target->ep0->waiter == waiter &&
        !xhci_ep0_late_reconcile(target->ep0, waiter))
      return XHCI_ROUTE_INVALID;

    return XHCI_ROUTE_MATCHED;
  }

  // Stop Endpoint may report its dequeue position
  // rather than the TRB belonging to the pending
  // transfer. This is a separate, verified path.
  if (stop && stop->armed && !stop->received &&
      xhci_stopped_code(event->completion_code)) {

    if (!ring || ring->pages == 0U ||
        event->parameter < ring->bus) return XHCI_ROUTE_INVALID;

    uint64_t offset = event->parameter - ring->bus;
    if (offset >= PAGE_SIZE || (offset % sizeof(xhci_trb_t)) != 0U)
      return XHCI_ROUTE_INVALID;

    if (!xhci_stop_event_record(stop, event, endpoint_id))
      return XHCI_ROUTE_INVALID;

    return XHCI_ROUTE_STOPPED;
  }

  return XHCI_ROUTE_UNMATCHED;
}

void xhci_waiter_release(xhci_event_waiter_t *waiter) {
  if (waiter)
    *waiter = (xhci_event_waiter_t){0};
}

const xhci_event_waiter_t *xhci_completion_at(unsigned int index) {
  return index < XHCI_EVENT_WAITERS ? &event_waiters[index] : NULL;
}
void xhci_completion_invalid_registration(void) {
  waiter_invalid_rejections++;
}
void xhci_completion_get_stats(xhci_completion_stats_t *stats) {
  *stats = (xhci_completion_stats_t){.high_water=waiter_high_water,
    .capacity_rejections=waiter_capacity_rejections,
    .duplicate_rejections=waiter_duplicate_rejections,
    .invalid_rejections=waiter_invalid_rejections};
}
bool xhci_completion_waiters_busy(const xhci_event_waiter_t *waiters,
    unsigned int count, uint8_t slot) {
  for (unsigned int i = 0; i < count; i++)
    if (waiters[i].active && waiters[i].slot_id == slot) return true;
  return false;
}
bool xhci_completion_slot_busy(uint8_t slot) {
  return xhci_completion_waiters_busy(event_waiters, XHCI_EVENT_WAITERS, slot);
}
xhci_route_result_t xhci_completion_deliver(const xhci_event_t *event,
    const xhci_route_target_t *target) {
  return xhci_completion_route(event, target, event_waiters, XHCI_EVENT_WAITERS);
}
