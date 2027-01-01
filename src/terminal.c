#include "terminal.h"
#include "el0_context.h"
#include "uart.h"
#include "instance_authority.h"

static terminal_info_t owner; // Zero initialisation is KERNEL ownership.

static void transition(terminal_state_t state) {
  owner.state = state;
  owner.transitions++;
}

static bool application_info(unsigned int id, el0_context_info_t *info) {
  return el0_context_get_info(id, info) && info->instance &&
      info->workload == EL0_WORKLOAD_APPLICATION &&
      el0_context_instance_live(id, info->instance);
}

static bool grant_eligible(unsigned int id, el0_context_info_t *info) {
  return application_info(id, info) &&
      el0_context_preparation_ready((process_ref_t){id,info->instance});
}

static bool association_live(void) {
  process_ref_t association = {owner.context_id, owner.instance};
  return instance_authority_held(&association,association);
}

bool terminal_request_grant(process_ref_t reference) {
  unsigned int id = reference.slot;
  if (!el0_context_associated(reference)) return false;
  el0_context_info_t info;
  if (owner.state != TERMINAL_KERNEL || !grant_eligible(id, &info))
    return false;
  owner.context_id = id;
  owner.instance = info.instance;
  transition(TERMINAL_GRANT_PENDING);
  return true;
}

static void terminal_revoke(void) {
  if (owner.state == TERMINAL_APPLICATION ||
      owner.state == TERMINAL_GRANT_PENDING)
    transition(TERMINAL_RECLAIM_PENDING);
}

void terminal_instance_revoke(unsigned int id, uint64_t instance) {
  if (instance && owner.context_id == id && owner.instance == instance)
    terminal_revoke();
}

bool terminal_instance_reclaimed(unsigned int id, uint64_t instance) {
  return !instance || owner.state == TERMINAL_KERNEL ||
      owner.context_id != id || owner.instance != instance;
}

void terminal_step(void) {
  if (!el0_context_foreground_quiescent())
    return;
  if (owner.state == TERMINAL_APPLICATION && !association_live())
    terminal_revoke();
  if (owner.state == TERMINAL_GRANT_PENDING) {
    el0_context_info_t info;
    if (!grant_eligible(owner.context_id, &info) ||
        info.instance != owner.instance) {
      terminal_revoke();
      return; // Failed grant must cross its own reclamation boundary.
    }
    if (!uart_rx_discard_pending())
      return;
    // New input after this empty observation belongs to the new epoch.
    // Do not discard again if final validation fails.
    if (grant_eligible(owner.context_id, &info) &&
        info.instance == owner.instance)
      transition(TERMINAL_APPLICATION);
    else
      terminal_revoke();
    return;
  }
  if (owner.state == TERMINAL_RECLAIM_PENDING && uart_rx_discard_pending()) {
    owner.context_id = 0;
    owner.instance = 0;
    transition(TERMINAL_KERNEL);
  }
}

terminal_info_t terminal_get_info(void) {
  return owner;
}

bool terminal_syscall_authorized(unsigned int caller) {
  el0_context_info_t info;
  return owner.state == TERMINAL_APPLICATION && caller == owner.context_id &&
      application_info(caller, &info) && info.instance == owner.instance &&
      info.state == EL0_CONTEXT_SYSCALL && el0_context_syscall_owned(caller);
}
bool terminal_wait_enrol(process_ref_t process,uint64_t *epoch) {
  if (!el0_context_associated(process) || !terminal_syscall_authorized(process.slot)) return false;
  *epoch=owner.transitions; return true;
}
bool terminal_wait_ready(process_ref_t process,uint64_t epoch,bool *ready) {
  *ready=false;
  if (owner.state!=TERMINAL_APPLICATION || owner.context_id!=process.slot ||
      owner.instance!=process.instance || owner.transitions!=epoch ||
      !el0_context_owned_live(process)) return false;
  *ready=uart_rx_ready(); return true;
}
