#include "el0_test.h"
#include "kernel_address.h"
#include "kernel_user_code.h"
#include "el0_context.h"
#include "mmu.h"
#include "string.h"
#include "application_image.h"
#include "development.h"
#include "page.h"

extern const char el0_test_check_resume[], el0_test_privileged[];
extern const char el0_test_fault_resume[], el0_test_exit_resume[];
extern uint64_t el0_test_enter(void);
extern void el0_test_prepare_stack(void *kernel_alias, vaddr_t execute_va);
extern const char el0_test_memory_begin_resume[], el0_test_read_done_resume[];
extern const char el0_test_write_done_resume[], el0_test_exec_resume[];
extern const char el0_test_kernel_read[], el0_test_kernel_read_resume[];
extern const char el0_test_code_write[], el0_test_code_write_resume[];
// The latter symbol is supplied by assembly in the EL0 executable page.
extern volatile uint64_t el0_test_code_canary;
volatile uint64_t el0_test_kernel_canary = EL0_TEST_KERNEL_CANARY;

enum test_stage {
  TEST_IDLE, TEST_ENTERED, TEST_CHECKED, TEST_FAULTED,
  TEST_READ_ARMED, TEST_READ_FAULTED,
  TEST_WRITE_ARMED, TEST_WRITE_FAULTED,
  TEST_EXEC_ARMED, TEST_EXEC_FAULTED
};
static enum test_stage stage;
// Points to the live continuation on the EL1 stack, never into EL0 memory.
static exception_frame_t *kernel_context;
static el0_test_result_t report;
static uint64_t entries;
static user_space_borrow_t serial_space;

bool el0_test_capture_execution(const exception_frame_t *frame,
    execution_evidence_t *e) {
  if (stage == TEST_IDLE || !kernel_context || !e || !frame ||
      (frame->spsr & 0x1fU)) return false;
  *e = (execution_evidence_t){.owner = EXECUTION_OWNER_SERIAL,
      .entry = entries};
  if (!user_space_lease_valid(serial_space)) return false;
  execution_evidence_capture(e, serial_space.space, frame);
  return e->captured;
}

// Validate the final high kernel and both user-only roots before entry.
static bool mappings_ready(void) {
  return mmu_enabled() && mmu_user_mappings_ready();
}
static paddr_t backing(const void *p) {
  paddr_t pa;
  return kernel_pointer_physical(p,1,&pa) ? pa : UINT64_MAX;
}

// Called only by the assembly launcher after saving the EL1 continuation.
void el0_test_begin(exception_frame_t *context) {
  kernel_context = context;
  stage = TEST_ENTERED;
  entries++;
}

static uint64_t context_failures(const exception_frame_t *frame) {
  uint64_t failures = 0;
  for (unsigned int i = 0; i < 31U; i++) {
    uint64_t expected = i == 0U ? EL0_TEST_RESULT :
        0x9abc567812340100ULL + i;
    if (frame->x[i] != expected)
      failures |= 1ULL << i;
  }
  uint64_t expected_sp = EL0_STACK_TOP - 16U;
  if (frame->sp != expected_sp || frame->sp_el0 != expected_sp)
    failures |= 1ULL << 31;
  if ((frame->spsr & 0xf000001fULL) != 0xa0000000ULL)
    failures |= 1ULL << 32;
  if ((frame->spsr & 0x3c0U) != (kernel_context->spsr & 0x3c0U))
    failures |= 1ULL << 33;
  return failures;
}

static bool svc_at(const exception_frame_t *frame, unsigned int immediate,
                   const char *resume) {
  return frame->esr == ((0x15ULL << 26) | (1ULL << 25) | immediate) &&
      frame->elr == (uintptr_t)resume;
}

// This is a diagnostic whitelist, not a general data-abort recovery path.
// Kernel aliases are absent L3 leaves; user code/stack permissions remain
// separately enforced. Require the exact level-3 status for this target,
// the lower-EL EC, AArch64 IL, WnR, valid FAR, and no EA/CM/S1PTW.
// ISV and its optional instruction-syndrome fields are not required.
static bool memory_fault(exception_frame_t *frame,
    el0_test_memory_fault_t test, vaddr_t site, const char *resume,
    vaddr_t target, bool write, bool execute) {
  unsigned int alias_fault =
      kernel_user_alias_fault(serial_space.space, target);
  uint64_t expected_esr = ((execute ? 0x20ULL : 0x24ULL) << 26) |
      (1ULL << 25) | (write ? 1ULL << 6 : 0) |
      (test == EL0_TEST_KERNEL_READ ? alias_fault : 0xfU);
  if ((test == EL0_TEST_KERNEL_READ && !alias_fault) ||
      (frame->esr & 0xfe0007ffULL) != expected_esr ||
      frame->far != target || frame->elr != site ||
      frame->x[10] != target ||
      (execute && frame->x[12] != (uintptr_t)resume))
    return false;

  // The address/continuation scratch registers were checked above.
  uint64_t scratch = (1ULL << 10) | (execute ? 1ULL << 12 : 0);
  report.failures |= context_failures(frame) & ~scratch;
  report.memory_faults[test] = (el0_test_fault_t){
    .observed = true, .esr = frame->esr, .far = frame->far
  };
  frame->elr = (uintptr_t)resume;
  return true;
}

bool el0_test_handle_exception(exception_frame_t *frame) {
  if (stage == TEST_IDLE || !kernel_context || frame->vector != 8U ||
      (frame->spsr & 0x1fU) != 0U)
    return false;

  uint64_t check_esr = (0x15ULL << 26) | (1ULL << 25) |
      EL0_TEST_CHECK_SVC;
  uint64_t exit_esr = (0x15ULL << 26) | (1ULL << 25) |
      EL0_TEST_EXIT_SVC;

  if (stage == TEST_ENTERED && frame->esr == check_esr &&
      frame->elr == (uintptr_t)el0_test_check_resume) {
    report.failures |= context_failures(frame);
    report.stack_read = frame->x[0] == EL0_TEST_RESULT;
    stage = TEST_CHECKED;
    // Preserve all EL0 registers, flags and stack across this SVC.
    return true;
  }

  if (stage == TEST_CHECKED && frame->esr == (1ULL << 25) &&
      frame->elr == (uintptr_t)el0_test_privileged) {
    report.failures |= context_failures(frame);
    report.privileged_fault = true;
    stage = TEST_FAULTED;
    // An undefined instruction saves the faulting PC, unlike SVC.
    frame->elr = (uintptr_t)el0_test_fault_resume;
    return true;
  }

  if ((stage == TEST_CHECKED || stage == TEST_FAULTED) &&
      svc_at(frame, EL0_TEST_MEMORY_BEGIN_SVC, el0_test_memory_begin_resume)) {
    report.failures |= context_failures(frame);
    stage = TEST_READ_ARMED;
    return true;
  }

  if (stage == TEST_READ_ARMED && memory_fault(frame, EL0_TEST_KERNEL_READ,
      (uintptr_t)el0_test_kernel_read, el0_test_kernel_read_resume,
      backing((const void *)&el0_test_kernel_canary), false, false)) {
    stage = TEST_READ_FAULTED;
    return true;
  }
  if ((stage == TEST_READ_ARMED || stage == TEST_READ_FAULTED) &&
      svc_at(frame, EL0_TEST_READ_DONE_SVC, el0_test_read_done_resume)) {
    report.failures |= context_failures(frame);
    stage = TEST_WRITE_ARMED;
    return true;
  }

  if (stage == TEST_WRITE_ARMED && memory_fault(frame, EL0_TEST_CODE_WRITE,
      (uintptr_t)el0_test_code_write, el0_test_code_write_resume,
      (uintptr_t)&el0_test_code_canary, true, false)) {
    stage = TEST_WRITE_FAULTED;
    return true;
  }
  if ((stage == TEST_WRITE_ARMED || stage == TEST_WRITE_FAULTED) &&
      svc_at(frame, EL0_TEST_WRITE_DONE_SVC, el0_test_write_done_resume)) {
    report.failures |= context_failures(frame);
    stage = TEST_EXEC_ARMED;
    return true;
  }

  // For an instruction abort, ELR identifies the faulting fetch target,
  // not the BR instruction. Only this prepared stack address is owned.
  if (stage == TEST_EXEC_ARMED && memory_fault(frame, EL0_TEST_STACK_EXEC,
      EL0_STACK_VA, el0_test_exec_resume,
      EL0_STACK_VA, false, true)) {
    stage = TEST_EXEC_FAULTED;
    return true;
  }

  if ((stage == TEST_EXEC_ARMED || stage == TEST_EXEC_FAULTED) &&
      frame->esr == exit_esr &&
      frame->elr == (uintptr_t)el0_test_exit_resume) {
    if (!mmu_restore_kernel_space())
      return false;
    report.failures |= context_failures(frame);
    if (!report.privileged_fault)
      report.failures |= 1ULL << 34;
    report.svc_roundtrip = true;
    report.completed = true;
    report.result = frame->x[0];
    // Restore from trusted EL1 storage. No EL0-supplied return address,
    // mode or GPR value is used to construct the kernel continuation.
    *frame = *kernel_context;
    kernel_context = NULL;
    stage = TEST_IDLE;
    return true;
  }

  return false;
}

bool el0_test_active(void) {
  return stage != TEST_IDLE;
}

bool el0_test_run(el0_test_result_t *result) {
  if (!result || stage != TEST_IDLE || entries == UINT64_MAX ||
      !el0_context_foreground_quiescent())
    return false;

  report = (el0_test_result_t){0};
  page_stats_t baseline,after;
  user_space_ref_t owners[2]={0};
  user_space_borrow_t borrows[2]={0};
  bool held[2]={false,false}, selected=false;
  bool accounting=page_get_stats(&baseline);
  report.mappings = accounting && mappings_ready();
  for (unsigned int n=0;n<2 && report.mappings;n++) {
    report.mappings=user_space_create(development_application(),USER_SPACE_DIAGNOSTIC,
        &owners[n])==USER_SPACE_OK;
    if (report.mappings) {
      held[n]=user_space_borrow(owners[n],&borrows[n]);
      report.mappings=held[n];
    }
  }
  if (report.mappings) {
    serial_space=borrows[0];
    selected=mmu_activate_borrowed_space(serial_space);
    report.mappings=selected && user_space_mapping_probe(serial_space,borrows[1]);
  }
  if (report.mappings) {
    // Factory construction zeroed all private backing. This known stack
    // instruction tests UXN, without creating an admitted process.
    el0_test_prepare_stack(serial_space.space->stack.alias,EL0_STACK_VA);
    report.kernel_failures = el0_test_enter();
    if (!mmu_restore_kernel_space())
      exception_panic(4, 0, (uintptr_t)el0_test_run, 0, 5);
    selected=false;
    report.kernel_memory_unchanged =
        el0_test_kernel_canary == EL0_TEST_KERNEL_CANARY;
    report.code_unchanged = *(const volatile uint64_t *)kernel_ram_pointer(
        (uintptr_t)&el0_test_code_canary,8) == EL0_TEST_CODE_CANARY;
  }
  // Restore idle before expiring leases or releasing any allocation. An
  // uncertain transition/ownership failure never authorizes forced release.
  if (selected && !mmu_restore_kernel_space())
    exception_panic(4, 0, (uintptr_t)el0_test_run, 0, 5);
  serial_space=(user_space_borrow_t){0};
  for (unsigned int n=0;n<2;n++) {
    if (held[n] && !user_space_return(borrows[n])) accounting=false;
    if (owners[n].generation && user_space_destroy(owners[n])!=USER_SPACE_OK)
      accounting=false;
  }
  accounting=accounting && page_get_stats(&after) &&
      !memcmp(&baseline,&after,sizeof(after));
  *result = report;
  return accounting && report.mappings && report.completed && report.svc_roundtrip &&
      report.privileged_fault && report.failures == 0U &&
      report.kernel_failures == 0U && report.stack_read &&
      report.kernel_memory_unchanged && report.code_unchanged &&
      report.memory_faults[EL0_TEST_KERNEL_READ].observed &&
      report.memory_faults[EL0_TEST_CODE_WRITE].observed &&
      report.memory_faults[EL0_TEST_STACK_EXEC].observed &&
      report.result == EL0_TEST_RESULT;
}
