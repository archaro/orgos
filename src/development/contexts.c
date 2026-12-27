#include "development.h"
#include "el0_diag_owner.h"
#include "development_procedures.h"
#include "el0_context_diag.h"
#include "el0_diag_support.h"
#include "application_image.h"
#include "console_output.h"
#include "string.h"

static unsigned char peer_stack[EL0_STACK_BYTES];
static unsigned char peer_data[EL0_APP_DATA_BYTES];

void development_contexts(unsigned int variant) {
  if (variant > EL0_CONTEXT_DIAG_ALIAS || !el0_diag_idle_ready() ||
      !el0_diag_contexts_empty()) {
    console_puts("Context procedure REFUSED: "
        "idle, EMPTY contexts required.\n");
    return;
  }
  bool pass = true;
  unsigned int rounds = variant == EL0_CONTEXT_DIAG_NORMAL ? 1 : 2;
  for (unsigned int bad = 0; bad < rounds; bad++) {
    bool owned[2] = {false, false};
    for (unsigned int id = 0; id < 2; id++) {
      owned[id] = el0_context_diag_create(id,development_application(),
          id == bad ? variant : EL0_CONTEXT_DIAG_NORMAL,
          diagnostic_created(id));
      pass &= owned[id];
    }
    // Fault payloads first yield, then attempt their forbidden read on the
    // second entry. Continue the independent peer through its six slices.
    for (unsigned int n = 0; pass && n < EL0_CONTEXT_SLICES; n++) {
      for (unsigned int id = 0; id < 2; id++) {
        el0_context_info_t before, after, state;
        exception_frame_t frame, returned;
        el0_context_get_info(id, &state);
        if (state.state != EL0_CONTEXT_READY &&
            state.state != EL0_CONTEXT_YIELDED)
          continue;
        unsigned int peer = (id ? 0U : 1U);
        const user_space_t *peer_space = el0_context_slot_space(peer);
        el0_context_get_info(peer, &before);
        el0_context_get_frame(peer, &frame);
        memcpy(peer_stack, peer_space->stack.alias, sizeof(peer_stack));
        memcpy(peer_data, peer_space->writable.alias, sizeof(peer_data));
        pass &= el0_context_diag_resume(diagnostic_reference(id));
        el0_context_get_info(peer, &after);
        el0_context_get_frame(peer, &returned);
        pass &= el0_diag_same_context(&before, &after) &&
            !memcmp(&frame, &returned, sizeof(frame)) &&
            !memcmp(peer_stack, peer_space->stack.alias, sizeof(peer_stack)) &&
            !memcmp(peer_data, peer_space->writable.alias,
                sizeof(peer_data));
      }
    }
    for (unsigned int id = 0; id < 2; id++) {
      el0_context_diag_info_t info;
      bool observed = el0_context_diag_get_info(id, &info);
      bool faulting = variant != EL0_CONTEXT_DIAG_NORMAL && id == bad;
      bool ok = observed && (faulting ? info.fault_test_passed : info.passed);
      pass &= ok;
      console_printf("Context %u variant %u: %s\n", id,
          faulting ? variant : EL0_CONTEXT_DIAG_NORMAL, ok ? "PASS" : "FAIL");
      el0_context_fault_t fault;
      if (el0_context_get_fault(diagnostic_reference(id), &fault))
        console_printf("  PC %016llx ESR %016llx FAR %016llx\n",
            (unsigned long long)fault.frame.elr,
            (unsigned long long)fault.frame.esr,
            (unsigned long long)fault.frame.far);
      if (owned[id]) pass &= diagnostic_retire(id);
    }
    if (!pass) break;
  }
  console_printf("Context isolation/cleanup: %s\n", pass ? "PASS" : "FAIL");
}
