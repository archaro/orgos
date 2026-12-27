#include "development.h"
#include "process_limits.h"
#include "el0_context_diag.h"
#include "el0_context_policy.h"
#include "el0_test.h"
#include "kernel_address.h"
#include "kernel_user_code.h"

extern const char el0_context_program[], el0_context_program_end[];
extern const char el0_context_program_resume[], el0_context_exit_resume[];
extern const char el0_context_fault_program[], el0_context_fault_read[];
extern const char el0_context_stack_fault_program[], el0_context_stack_read[];
extern const char syscall_diag_exit_resume[];
extern const char ipc_client_exit_resume[];
extern volatile uint64_t el0_test_kernel_canary;

// Workload verification only. Lifecycle, frames and roots live in the
// execution mechanism; this state never retains a transition pointer.
typedef struct {
  el0_context_diag_variant_t variant;
  uint64_t instance;
  uint64_t context_failures;
  paddr_t fault_target;
  unsigned int alias_fault;
  bool stack_ok;
  bool passed;
  bool fault_test_passed;
} diagnostic_t;
static diagnostic_t diagnostics[EL0_CONTEXT_COUNT];

static uint64_t pattern(unsigned int id, unsigned int reg) {
  return 0x9abc567812340100ULL + ((uint64_t)id << 32) + reg;
}

// Fixed kernel alias, never the SP or a pointer supplied by EL0.
static volatile uint64_t *diagnostic_stack(unsigned int id) {
  return (volatile uint64_t
      *)((uintptr_t)el0_context_slot_space(id)->stack.alias +
      (EL0_STACK_TOP - EL0_STACK_VA) - EL0_CONTEXT_STACK_BYTES);
}

el0_context_trap_t el0_context_classify_svc(el0_workload_t workload,
    const exception_frame_t *frame) {
  if (workload != EL0_WORKLOAD_DIAGNOSTIC || !frame)
    return EL0_CONTEXT_TRAP_FAULT;
  // Finite additional workloads terminate only at these exact sites.
  // Other diagnostic SVC sites remain faults; general svc #0 is mechanism.
  if ((frame->elr == (uintptr_t)syscall_diag_exit_resume ||
       frame->elr == (uintptr_t)ipc_client_exit_resume) &&
      frame->esr == ((0x15ULL << 26) | (1ULL << 25) |
                     EL0_CONTEXT_EXIT_SVC))
    return EL0_CONTEXT_TRAP_EXIT;
  if ((frame->elr & 3U) != 0U ||
      frame->elr < (uintptr_t)el0_context_program ||
      frame->elr >= (uintptr_t)el0_context_program_end)
    return EL0_CONTEXT_TRAP_FAULT;
  if (frame->esr == ((0x15ULL << 26) | (1ULL << 25) |
                     EL0_CONTEXT_YIELD_SVC))
    return EL0_CONTEXT_TRAP_YIELD;
  if (frame->esr == ((0x15ULL << 26) | (1ULL << 25) |
                     EL0_CONTEXT_EXIT_SVC))
    return EL0_CONTEXT_TRAP_EXIT;
  return EL0_CONTEXT_TRAP_FAULT;
}

bool el0_context_diag_create(unsigned int id,
    const application_t *application,
    el0_context_diag_variant_t variant, process_ref_t *created) {
  if (id >= EL0_CONTEXT_COUNT || variant < EL0_CONTEXT_DIAG_NORMAL ||
      variant > EL0_CONTEXT_DIAG_ALIAS)
    return false;
  const char *program = variant >= EL0_CONTEXT_DIAG_CROSS ?
      el0_context_stack_fault_program : variant == EL0_CONTEXT_DIAG_FAULT ?
      el0_context_fault_program : el0_context_program;
  exception_frame_t initial = {
    .elr = (uintptr_t)program, .sp = EL0_STACK_TOP,
    .sp_el0 = EL0_STACK_TOP, .spsr = 0xa0000000ULL
  };
  for (unsigned int reg = 2U; reg < 31U; reg++)
    initial.x[reg] = pattern(id, reg);
  if (!(el0_context_create_diagnostic(id,application, &initial, created) == PROCESS_OK))
    return false;
  // Admission and clearing belong to execution. Only the fixed payload's
  // target is initialized here, in that now-owned backing before entry.
  paddr_t fault_target;
  if (variant >= EL0_CONTEXT_DIAG_CROSS) {
    unsigned int target = variant == EL0_CONTEXT_DIAG_CROSS ? (id ? 0U : 1U) : id;
    const user_space_t *target_space = el0_context_slot_space(target);
    fault_target = target_space ? target_space->stack.physical.start : 0;
    diagnostic_stack(id)[EL0_CONTEXT_TARGET_OFFSET / 8] = fault_target;
  } else if (!kernel_pointer_physical(
      (const void *)&el0_test_kernel_canary, 1U, &fault_target)) {
    fault_target = UINT64_MAX;
  }
  el0_context_info_t execution;
  el0_context_get_info(id, &execution);
  diagnostics[id] = (diagnostic_t){.variant = variant,
    .instance = execution.instance, .stack_ok = true,
    .fault_target = fault_target,
    .alias_fault = kernel_user_alias_fault(el0_context_slot_space(id),
        fault_target)};
  return true;
}

bool el0_context_diag_get_info(unsigned int id,
    el0_context_diag_info_t *info) {
  if (!info)
    return false;
  *info = (el0_context_diag_info_t){0};
  if (!el0_context_get_info(id, &info->execution))
    return false;
  const diagnostic_t *diag = &diagnostics[id];
  if (info->execution.workload != EL0_WORKLOAD_DIAGNOSTIC ||
      !diag->instance || diag->instance != info->execution.instance)
    return true;
  info->applicable = true;
  info->context_failures = diag->context_failures;
  info->stack_ok = diag->stack_ok;
  info->passed = diag->passed;
  info->fault_test = diag->variant != EL0_CONTEXT_DIAG_NORMAL;
  info->fault_test_passed = diag->fault_test_passed;
  info->cross_stack_test = diag->variant == EL0_CONTEXT_DIAG_CROSS;
  info->own_alias_test = diag->variant == EL0_CONTEXT_DIAG_ALIAS;
  return true;
}

// These checks decide only the diagnostic verdict, never fault ownership.
static uint64_t check_saved_status(const el0_context_info_t *info,
    const exception_frame_t *frame) {
  uint64_t failures = 0;
  vaddr_t stack = EL0_STACK_TOP - EL0_CONTEXT_STACK_BYTES;
  if (frame->sp != stack || frame->sp_el0 != stack)
    failures |= 1ULL << 31;
  if ((frame->spsr & 0xf000001fULL) != 0xa0000000ULL)
    failures |= 1ULL << 32;
  if ((frame->spsr & 0x3c0U) != info->expected_daif)
    failures |= 1ULL << 33;
  return failures;
}

static uint64_t check_resumed_snapshot(const volatile uint64_t *stack,
    const exception_frame_t *previous) {
  uint64_t failures = 0;
  for (unsigned int i = 0; i < 31U; i++) {
    if (stack[i] != previous->x[i])
      failures |= 1ULL << i;
  }
  if (stack[31] != (previous->spsr & 0xf0000000ULL))
    failures |= 1ULL << 32;
  if (stack[32] != previous->sp_el0)
    failures |= 1ULL << 31;
  return failures;
}

static uint64_t check_frame(unsigned int id, const el0_context_info_t *info,
    const exception_frame_t *frame) {
  uint64_t failures = 0;
  for (unsigned int i = 0; i < 31U; i++) {
    uint64_t expected = i == 0U ? info->resumptions * 7U :
        i == 1U ? info->resumptions : pattern(id, i);
    if (frame->x[i] != expected)
      failures |= 1ULL << i;
  }
  failures |= check_saved_status(info, frame);
  const char *pc = info->state == EL0_CONTEXT_YIELDED ?
      el0_context_program_resume : el0_context_exit_resume;
  if (frame->elr != (uintptr_t)pc)
    failures |= 1ULL << 34;
  if (info->resumptions > EL0_CONTEXT_SLICES ||
      (info->resumptions < EL0_CONTEXT_SLICES &&
       info->state != EL0_CONTEXT_YIELDED) ||
      (info->resumptions == EL0_CONTEXT_SLICES &&
       info->state != EL0_CONTEXT_EXITED))
    failures |= 1ULL << 35;
  return failures;
}

static void check_fault_test(unsigned int id, const el0_context_info_t *info,
    const el0_context_fault_t *fault, const exception_frame_t *previous) {
  diagnostic_t *diag = &diagnostics[id];
  bool alias = diag->variant >= EL0_CONTEXT_DIAG_CROSS;
  // Expected fixture policy was captured at admission, not reconstructed
  // from current peer backing or a historical root after the fault.
  paddr_t target = diag->fault_target;
  const exception_frame_t *frame = &fault->frame;
  const char *site = alias ? el0_context_stack_read : el0_context_fault_read;
  unsigned int alias_fault = diag->alias_fault;
  bool expected = diag->variant != EL0_CONTEXT_DIAG_NORMAL &&
      info->resumptions == 2U && info->yields == 1U && info->result == 7U &&
      frame->elr == (uintptr_t)site &&
      alias_fault &&
      (frame->esr & 0xfe0007ffULL) ==
          (0x92000000ULL | alias_fault) &&
      fault->far_valid && frame->far == target;
  if (!expected)
    return;

  uint64_t failures = 0;
  for (unsigned int i = 0; i < 31U; i++) {
    uint64_t expected_reg = i == 0U ? 7U : i == 1U ? 1U :
        i == 3U ? target : pattern(id, i);
    if (frame->x[i] != expected_reg)
      failures |= 1ULL << i;
  }
  failures |= check_saved_status(info, frame);
  diag->context_failures |= failures;
  // Only the known test site permits inspection of fixed high backing.
  // No arbitrary fault PC/SP or other user pointer is ever dereferenced.
  const volatile uint64_t *stack = diagnostic_stack(id);
  diag->context_failures |= check_resumed_snapshot(stack, previous);
  if (stack[EL0_CONTEXT_PROGRESS_OFFSET / 8] != 7U ||
      stack[EL0_CONTEXT_GUARD_OFFSET / 8] != pattern(id, 2) ||
      stack[EL0_CONTEXT_PATTERN_OFFSET / 8] != pattern(id, 3) ||
      stack[EL0_CONTEXT_VARIANT_OFFSET / 8] != (alias ? 2U : 1U) ||
      (alias && stack[EL0_CONTEXT_TARGET_OFFSET / 8] != target) ||
      el0_test_kernel_canary != EL0_TEST_KERNEL_CANARY)
    diag->stack_ok = false;
  diag->fault_test_passed = diag->context_failures == 0 &&
      info->kernel_failures == 0 && diag->stack_ok &&
      el0_context_info_switch_valid(info) && info->stack_mapping.valid;
}

bool el0_context_diag_resume(process_ref_t reference) {
  if (!el0_context_associated(reference)) return false;
  unsigned int id = reference.slot;
  el0_context_info_t info;
  if (!el0_context_get_info(id, &info) ||
      info.workload != EL0_WORKLOAD_DIAGNOSTIC)
    return false;
  diagnostic_t *diag = &diagnostics[id];
  if (!diag->instance || diag->instance != info.instance ||
      diag->context_failures || !diag->stack_ok)
    return false;
  exception_frame_t previous;
  if (!el0_context_get_frame(id, &previous))
    return false;
  if (info.state == EL0_CONTEXT_READY && diag->variant == EL0_CONTEXT_DIAG_CROSS) {
    const user_space_t *peer=el0_context_slot_space((id ? 0U : 1U));
    if (!peer) return false;
    diag->fault_target=peer->stack.physical.start;
    diag->alias_fault=kernel_user_alias_fault(el0_context_space(reference),
        diag->fault_target);
    diagnostic_stack(id)[EL0_CONTEXT_TARGET_OFFSET/8]=diag->fault_target;
  }
  bool resuming = info.state == EL0_CONTEXT_YIELDED;
  if (!el0_context_resume(reference))
    return false;
  if (!el0_context_get_info(id, &info))
    return false;
  if (info.state == EL0_CONTEXT_FAULTED) {
    el0_context_fault_t fault;
    if (!el0_context_get_fault(reference, &fault))
      return false;
    check_fault_test(id, &info, &fault, &previous);
    diag->fault_test_passed &= fault.evidence.captured &&
        fault.evidence.finalized && fault.evidence.continuation_valid &&
        fault.evidence.owner == EXECUTION_OWNER_PROCESS &&
        fault.evidence.process.slot == id &&
        fault.evidence.process.instance == reference.instance &&
        fault.evidence.entry == info.resumptions;
    return true;
  }
  exception_frame_t frame;
  if (!el0_context_get_frame(id, &frame))
    return false;
  diag->context_failures |= check_frame(id, &info, &frame);
  const volatile uint64_t *stack = diagnostic_stack(id);
  if (resuming)
    diag->context_failures |= check_resumed_snapshot(stack, &previous);
  if (stack[EL0_CONTEXT_PROGRESS_OFFSET / 8] != info.result ||
      stack[EL0_CONTEXT_GUARD_OFFSET / 8] != pattern(id, 2) ||
      stack[EL0_CONTEXT_PATTERN_OFFSET / 8] != pattern(id, 3))
    diag->stack_ok = false;
  diag->passed = diag->variant == EL0_CONTEXT_DIAG_NORMAL &&
      info.state == EL0_CONTEXT_EXITED &&
      info.resumptions == EL0_CONTEXT_SLICES && info.yields == 5U &&
      info.result == 42U && diag->stack_ok && diag->context_failures == 0U &&
      info.kernel_failures == 0U && el0_context_info_switch_valid(&info) &&
      info.stack_mapping.valid;
  return true;
}
