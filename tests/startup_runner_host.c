// SPDX-License-Identifier: MIT
// Production diagnostic/lifecycle/dispatcher with synthetic EL0 transitions.
#include "../src/exceptions.h"
static void startup_transition(const exception_frame_t *user,
    exception_frame_t *event, unsigned int id);
#define TEST_STARTUP
#define main admission_fixture_main
#define checks admission_checks
#define initialised admission_initialised
#define unchanged admission_unchanged
#include "context_admission_host.c"
#undef main
#undef checks
#undef initialised
#undef unchanged
#include <stdarg.h>
#include "../src/application_admission_diag.c"

static unsigned int entries, pumps, calibration;
void console_puts(const char *text) { (void)text; }
void console_printf(const char *format, ...) { (void)format; }
void usb_service(void) { pumps++; }
void console_midi_service(void) { pumps++; }
void mmu_get_info(mmu_info_t *info) {
  *info = (mmu_info_t){.ttbr0 = current_root, .ttbr1 = 0x4000,
      .tcr = MMU_TCR_DUAL_4K, .mair = MMU_MAIR_DEVICE_NC_WB};
}

static void startup_transition(const exception_frame_t *user,
    exception_frame_t *event, unsigned int id) {
  unsigned int step = contexts[id].info.resumptions;
  assert(step >= 1 && step <= STARTUP_STEPS);
  if (step == 1) {
    assert(user->elr == application_image.entry && user->x[30] == 0);
    // Synthetic private mutation stands in for C workload state.
    data_pages[id][100] = (unsigned char)(id + 1);
    stacks[id][200] = (unsigned char)(id + 7);
  } else {
    assert(data_pages[id][100] == id + 1 && stacks[id][200] == id + 7);
  }
  entries++;
  event->sp = event->sp_el0 = EL0_STACK_TOP - 128;
  event->elr = application_image.entry + 8;
  event->x[8] = step == 4 ? SYSCALL_EXIT :
      step == 2 ? SYSCALL_GET_CONTEXT_ID : SYSCALL_NOP;
  memset(event->x, 0, 6 * sizeof(uint64_t));
  if (step == 4)
    event->x[0] = id ? (uint64_t)(int64_t)-17 : 0;
  if (calibration == 1)
    event->esr = 0xf2000000; // Contained fault must fail.
  if (calibration == 2)
    event->x[8] = SYSCALL_IPC_CALL; // Unexpected call must not be serviced.
  if (calibration == 3 && step == 4)
    event->x[0] = 101; // Application self-check failure is not a pass.
  if (calibration == 4)
    data_pages[1U - id][200] ^= 1; // Peer isolation oracle calibration.
}

int main(void) {
  uint32_t svc = 0xd4000001;
  memcpy(code + 4, &svc, sizeof(svc));
  for (calibration = 0; calibration <= 4; calibration++) {
    entries = pumps = 0;
    application_startup_test();
    assert(el0_diag_contexts_empty() && el0_diag_idle_ready());
    assert(!servicing && !active && !kernel_return);
    if (!calibration) {
      assert(!failures && entries == 12 && pumps == 24);
    } else {
      assert(failures && entries <= 12);
    }
  }
  calibration = 0;
  assert(el0_context_start_application(1));
  capture();
  entries = 0;
  application_startup_test();
  assert(entries == 0);
  admission_unchanged();
  assert(el0_context_reset(1));
  environment = false;
  application_startup_test();
  assert(entries == 0);
  environment = true;
  puts("PASS: production startup runner, lifecycle and dispatcher; 12 synthetic "
       "entries, direct restart, peer preservation, 4 failure calibrations "
       "and refusal without ownership");
  return 0;
}
