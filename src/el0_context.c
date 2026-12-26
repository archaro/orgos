#include "process_limits.h"
#include "el0_context.h"
#include "development_config.h"
#include "el0_context_policy.h"
#include "el0_test.h"
#include "mmu.h"
#include "string.h"
#include "syscall_abi.h"
#include "application_image.h"
#include "kernel_address.h"
#include "kernel_user_code.h"
#include "execution_timer.h"
#include "execution_watchdog_diag.h"

extern uint64_t el0_context_switch(void);

// Persistent execution ownership, with no pointer into a transition stack.
typedef struct {
  const user_space_t *space;
  exception_frame_t saved;
  el0_context_info_t info;
  el0_context_timeout_t timeout;
  el0_context_fault_t fault;
} el0_slot_t;
static el0_slot_t contexts[EL0_CONTEXT_COUNT];
static uint64_t last_instance; // Never reused, including after reset.

// Borrowed only for the single explicit foreground transition.
static el0_slot_t *active;
static exception_frame_t *kernel_return;
// Foreground-only service ownership, never a borrowed stack/frame pointer.
static el0_slot_t *servicing;

bool el0_context_empty(unsigned int slot) {
  return slot < EL0_CONTEXT_COUNT &&
      contexts[slot].info.state == EL0_CONTEXT_EMPTY &&
      !contexts[slot].info.instance;
}

bool el0_context_reference(unsigned int slot, process_ref_t *reference) {
  if (!reference) return false;
  *reference = (process_ref_t){0};
  if (slot >= EL0_CONTEXT_COUNT || !contexts[slot].info.instance)
    return false;
  *reference = (process_ref_t){slot, contexts[slot].info.instance};
  return true;
}

bool el0_context_associated(process_ref_t reference) {
  return reference.slot < EL0_CONTEXT_COUNT && reference.instance &&
      contexts[reference.slot].info.instance == reference.instance;
}

bool el0_context_live(process_ref_t reference) {
  return el0_context_instance_live(reference.slot, reference.instance);
}

static bool admission_target(process_ref_t expected) {
  return expected.instance ? el0_context_associated(expected) :
      el0_context_empty(expected.slot);
}

static bool reuse_allowed(const el0_slot_t *ctx, unsigned int id) {
  return !ctx->info.instance ||
      ((ctx->info.lifetime != EL0_INSTANCE_TERMINATED ||
        ctx->info.reclamation == INSTANCE_RECLAIM_COMPLETE) &&
       instance_resources_status(id, ctx->info.instance) ==
           INSTANCE_RECLAIM_COMPLETE);
}

static void terminate(el0_slot_t *ctx, el0_termination_t reason) {
  ctx->info.lifetime = EL0_INSTANCE_TERMINATED;
  ctx->info.termination = reason;
  unsigned int id = (unsigned int)(ctx - contexts);
  // No fallible or hardware operation. Revoke now, reconcile in foreground.
  instance_resources_revoke(id, ctx->info.instance);
  ctx->info.reclamation = instance_resources_status(id, ctx->info.instance);
}

bool el0_context_foreground_quiescent(void) {
  return !active && !kernel_return && !servicing && !el0_test_active();
}

bool el0_context_instance_live(unsigned int id, uint64_t instance) {
  if (id >= EL0_CONTEXT_COUNT || !instance)
    return false;
  const el0_context_info_t *info = &contexts[id].info;
  return info->instance == instance && info->lifetime == EL0_INSTANCE_LIVE &&
      !info->kernel_failures &&
      (info->state == EL0_CONTEXT_READY || info->state == EL0_CONTEXT_RUNNING ||
       info->state == EL0_CONTEXT_YIELDED || info->state == EL0_CONTEXT_SYSCALL);
}

void el0_context_reclaim_step(void) {
  if (!el0_context_foreground_quiescent())
    return;
  instance_resources_step();
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    el0_slot_t *ctx = &contexts[id];
    if (ctx->info.lifetime == EL0_INSTANCE_TERMINATED)
      ctx->info.reclamation = instance_resources_status(id, ctx->info.instance);
  }
}

bool el0_context_terminate(process_ref_t reference) {
  unsigned int id = reference.slot;
  uint64_t instance = reference.instance;
  if (!el0_context_associated(reference)) return false;
  if (id >= EL0_CONTEXT_COUNT || !instance ||
      !el0_context_foreground_quiescent())
    return false;
  el0_slot_t *ctx = &contexts[id];
  if (ctx->info.instance != instance ||
      ctx->info.workload != EL0_WORKLOAD_APPLICATION)
    return false;
  if (ctx->info.lifetime == EL0_INSTANCE_TERMINATED)
    return true;
  const mmu_address_space_t *kernel = mmu_kernel_address_space();
  if (!kernel || mmu_current_root() != kernel->root_physical)
    return false;
  ctx->info.state = EL0_CONTEXT_EXITED;
  terminate(ctx, EL0_TERMINATION_TRUSTED);
  return true;
}

static bool ownership_valid(unsigned int id) {
  const el0_slot_t *ctx = &contexts[id];
  const user_space_t *space = mmu_context_user_space(id);
  return space && ctx->space == space && user_space_owned(space) &&
      ctx->info.instance &&
      ctx->info.address_space_root == space->space->root_physical &&
      ctx->info.physical_stack == space->stack.physical.start &&
      ctx->info.physical_data == space->writable.physical.start &&
      ctx->info.virtual_stack == space->image->stack.start &&
      application_image_descriptor_valid(space->image) &&
      (ctx->info.workload == EL0_WORKLOAD_DIAGNOSTIC ||
       ctx->info.workload == EL0_WORKLOAD_APPLICATION);
}

bool el0_context_owns_stack(unsigned int id) {
  if (id >= EL0_CONTEXT_COUNT)
    return false;
  el0_context_state_t state = contexts[id].info.state;
  return state == EL0_CONTEXT_READY || state == EL0_CONTEXT_RUNNING ||
      state == EL0_CONTEXT_YIELDED || state == EL0_CONTEXT_FAULTED ||
      state == EL0_CONTEXT_SYSCALL ||
      state == EL0_CONTEXT_INTERRUPTED ||
      (state == EL0_CONTEXT_EXITED && !reuse_allowed(&contexts[id], id));
}

bool el0_context_user_memory_ready(unsigned int id) {
  // The existing synchronous service claim pins sealed tables and rejects
  // lifecycle mutation. Recheck live state here; claim boundaries still
  // require the complete topology audit before admission and completion.
  if (id >= EL0_CONTEXT_COUNT || active || kernel_return ||
      el0_test_active() || !mmu_enabled() ||
      !(servicing == &contexts[id] ? mmu_user_mappings_live() :
        mmu_user_mappings_ready()))
    return false;
  const el0_slot_t *ctx = &contexts[id];
  const user_space_t *description = mmu_context_user_space(id);
  const mmu_address_space_t *space = description ? description->space : NULL;
  const mmu_address_space_t *kernel = mmu_kernel_address_space();
  return ctx->info.lifetime == EL0_INSTANCE_LIVE &&
      (ctx->info.state == EL0_CONTEXT_READY ||
          ctx->info.state == EL0_CONTEXT_YIELDED ||
          ctx->info.state == EL0_CONTEXT_SYSCALL) &&
      space && kernel && ownership_valid(id) &&
      space->state == MMU_SPACE_SEALED &&
      mmu_current_root() == kernel->root_physical;
}

const user_space_t *el0_context_memory_space(unsigned int id) {
  return el0_context_user_memory_ready(id) ? contexts[id].space : NULL;
}

bool el0_context_syscall_begin(unsigned int id, el0_syscall_request_t *call) {
  if (!call || servicing || !el0_context_user_memory_ready(id) ||
      contexts[id].info.state != EL0_CONTEXT_SYSCALL)
    return false;
  el0_slot_t *ctx = &contexts[id];
  *call = (el0_syscall_request_t){.operation = ctx->saved.x[8]};
  for (unsigned int i = 0; i < 6; i++)
    call->arguments[i] = ctx->saved.x[i];
  servicing = ctx;
  return true;
}

bool el0_context_syscall_owned(unsigned int id) {
  return id < EL0_CONTEXT_COUNT && servicing == &contexts[id] &&
      contexts[id].info.state == EL0_CONTEXT_SYSCALL &&
      el0_context_user_memory_ready(id);
}

bool el0_context_syscall_complete(unsigned int id, int64_t status,
    uint64_t result) {
  if (!el0_context_syscall_owned(id) || !mmu_user_mappings_ready())
    return false;
  el0_slot_t *ctx = &contexts[id];
  ctx->saved.x[0] = (uint64_t)status;
  ctx->saved.x[1] = status ? 0 : result;
  ctx->info.state = EL0_CONTEXT_YIELDED;
  servicing = NULL;
  return true;
}

bool el0_context_syscall_exit(unsigned int id, int32_t status) {
  if (!el0_context_syscall_owned(id) ||
      contexts[id].info.workload != EL0_WORKLOAD_APPLICATION ||
      !mmu_user_mappings_ready())
    return false;
  el0_slot_t *ctx = &contexts[id];
  ctx->info.completion_reason = EL0_COMPLETION_APPLICATION_EXIT;
  ctx->info.exit_status = status;
  ctx->info.state = EL0_CONTEXT_EXITED;
  terminate(ctx, EL0_TERMINATION_EXIT);
  servicing = NULL;
  return true;
}

static bool initial_state_valid(const user_space_t *space,
    const exception_frame_t *frame) {
  return frame && space->diagnostic.executable && (frame->elr & 3U) == 0U &&
      frame->elr >= space->diagnostic.range.start &&
      frame->elr < space->diagnostic.range.end &&
      frame->sp == frame->sp_el0 && (frame->sp & 15U) == 0U &&
      frame->sp >= space->image->stack.start &&
      frame->sp <= space->image->stack.end &&
      (frame->spsr & ~0xf0000000ULL) == 0U;
}

static bool start(process_ref_t expected, const exception_frame_t *initial,
    el0_workload_t workload, unsigned int fixture, process_ref_t *created) {
  unsigned int id = expected.slot;
  if (!admission_target(expected)) return false;
  const user_space_t *description = mmu_context_user_space(id);
  if (!description) return false;
  if ((!ORGOS_DEVELOPMENT &&
       (workload != EL0_WORKLOAD_APPLICATION || fixture)) ||
      fixture > 3 || id >= EL0_CONTEXT_COUNT || active || kernel_return || servicing ||
      last_instance == UINT64_MAX ||
      (contexts[id].info.state != EL0_CONTEXT_EMPTY &&
       contexts[id].info.state != EL0_CONTEXT_EXITED) ||
      !reuse_allowed(&contexts[id], id) ||
      el0_test_active() || !mmu_enabled() || !mmu_user_mappings_ready() ||
      (workload == EL0_WORKLOAD_DIAGNOSTIC &&
       !initial_state_valid(description, initial)))
    return false;
  const mmu_address_space_t *space = description->space;
  const mmu_address_space_t *kernel = mmu_kernel_address_space();
  paddr_t physical = description->stack.physical.start;
  paddr_t data_physical = description->writable.physical.start;
  paddr_t checked;
  void *stack = description->stack.alias;
  unsigned char *data = description->writable.alias;
  if (!space || !kernel || space->state != MMU_SPACE_SEALED ||
      physical == UINT64_MAX || data_physical == UINT64_MAX ||
      !stack || !data ||
      (physical >= data_physical ?
       physical - data_physical < EL0_APP_DATA_BYTES :
       data_physical - physical < EL0_STACK_BYTES) ||
      !kernel_pointer_physical(stack, EL0_STACK_TOP - EL0_STACK_VA,
                               &checked) || checked != physical ||
      !kernel_pointer_physical(data, EL0_APP_DATA_BYTES,
                               &checked) || checked != data_physical ||
      mmu_current_root() != kernel->root_physical)
    return false;

  const application_image_t *image = NULL;
  exception_frame_t prepared;
  size_t offset = 0;
  if (workload == EL0_WORKLOAD_APPLICATION) {
    image = description->image;
    // mmu_user_mappings_ready above checks the entire immutable topology;
    // this additionally binds the admitted entry to its intended RX leaf.
    if (!application_image_descriptor_valid(image) ||
        !kernel_user_instruction_valid(description, image->entry, &checked) ||
        image->data_start < image->writable.start ||
        image->data_start > image->writable.end ||
        image->data_size > image->writable.end - image->data_start ||
        image->data_offset > image->payload_size ||
        image->data_size > image->payload_size - image->data_offset ||
        (image->data_size && !kernel_pointer_physical(image->data_template,
            image->data_size, &checked)) ||
        (image->stack.end & 15U))
      return false;
    offset = (size_t)(image->data_start - image->writable.start);
    prepared = (exception_frame_t){.elr = image->entry,
        .sp = image->stack.end, .sp_el0 = image->stack.end};
#if ORGOS_DEVELOPMENT
    if (fixture) {
      extern const char execution_watchdog_spin[], syscall_diag_bad_fault[];
      extern const char console_completion_fixture[];
      const char *entry = fixture == 1 ? execution_watchdog_spin :
          fixture == 2 ? syscall_diag_bad_fault : console_completion_fixture;
      if (!execution_watchdog_ready() ||
          !kernel_user_instruction_valid(description,
              (uintptr_t)entry, &checked))
        return false;
      prepared.elr = (uintptr_t)entry;
    }
#endif
  } else {
    // Copy first: a trusted diagnostic caller may supply a frame through
    // its old backing alias. Scrubbing must not erase the input frame.
    prepared = *initial;
  }
  // Commit boundary: no fallible operation follows the first write.
  if (contexts[id].info.instance)
    instance_resources_revoke(id, contexts[id].info.instance);
  memset(data, 0, EL0_APP_DATA_BYTES);
  memset(stack, 0, EL0_STACK_TOP - EL0_STACK_VA);
  if (image && image->data_size)
    memcpy(data + offset, image->data_template, image->data_size);
  el0_slot_t *ctx = &contexts[id];
  ctx->space = description;
  ctx->timeout = (el0_context_timeout_t){0};
  ctx->fault = (el0_context_fault_t){0};
  ctx->saved = prepared;
  ctx->info = (el0_context_info_t){
    .state = EL0_CONTEXT_READY, .workload = workload,
    .instance = ++last_instance, .physical_data = data_physical,
    .lifetime = EL0_INSTANCE_LIVE, .reclamation = INSTANCE_RECLAIM_NONE,
    .virtual_stack = EL0_STACK_VA,
    .physical_stack = physical, .address_space_root = space->root_physical
  };
  if (created) *created = (process_ref_t){id, ctx->info.instance};
  return true;
}

#if ORGOS_DEVELOPMENT
bool el0_context_start(process_ref_t expected,
    const exception_frame_t *initial, process_ref_t *created) {
  return start(expected, initial, EL0_WORKLOAD_DIAGNOSTIC, false, created);
}
#endif

bool el0_context_start_application(process_ref_t expected,
    process_ref_t *created) {
  return start(expected, NULL, EL0_WORKLOAD_APPLICATION, false, created);
}

// Named development fixture only; no arbitrary entry/image/frame API.
#if ORGOS_DEVELOPMENT
bool el0_context_start_watchdog_fixture(process_ref_t expected,
    process_ref_t *created) {
  return start(expected, NULL, EL0_WORKLOAD_APPLICATION, true, created);
}
bool el0_context_start_console_fault_fixture(process_ref_t expected,
    process_ref_t *created) {
  return start(expected, NULL, EL0_WORKLOAD_APPLICATION, 2, created);
}
bool el0_context_start_console_completion_fixture(process_ref_t expected,
    process_ref_t *created) {
  return start(expected, NULL, EL0_WORKLOAD_APPLICATION, 3, created);
}
#endif

bool el0_context_reset(process_ref_t reference) {
  unsigned int id = reference.slot;
  // Empty reset is an observational no-op, never a wildcard for an occupant.
  if (!reference.instance) return el0_context_empty(id) &&
      el0_context_foreground_quiescent();
  if (!el0_context_associated(reference)) return false;
  if (id >= EL0_CONTEXT_COUNT || !el0_context_foreground_quiescent() ||
      contexts[id].info.state == EL0_CONTEXT_INTERRUPTED ||
      !reuse_allowed(&contexts[id], id))
    return false;
  if (contexts[id].info.instance)
    instance_resources_revoke(id, contexts[id].info.instance);
  contexts[id] = (el0_slot_t){0};
  return true;
}

bool el0_context_get_info(unsigned int id, el0_context_info_t *result) {
  if (!result)
    return false;
  *result = (el0_context_info_t){0};
  if (id >= EL0_CONTEXT_COUNT)
    return false;
  *result = contexts[id].info;
  return true;
}

static bool fault_far_valid(uint64_t esr) {
  // Cortex-A72 TRM, ESR_EL1/FAR_EL1 register descriptions:
  // https://documentation-service.arm.com/static/5e7b6c287158f500bd5bfb61
  // FAR is meaningful for aborts, PC alignment and watchpoints.
  // For aborts/watchpoints FnV (bit 10) marks an unavailable fault address.
  unsigned int ec = (unsigned int)((esr >> 26) & 0x3fU);
  if (ec == 0x22U)
    return true;
  return (ec == 0x20U || ec == 0x24U || ec == 0x34U) &&
      (esr & (1ULL << 10)) == 0;
}

bool el0_context_get_fault(process_ref_t reference, el0_context_fault_t
    *fault) {
  unsigned int id = reference.slot;
  if (!fault)
    return false;
  *fault = (el0_context_fault_t){0};
  if (!el0_context_associated(reference))
    return false;
  const el0_slot_t *ctx = &contexts[id];
  if (ctx->info.state != EL0_CONTEXT_FAULTED)
    return false;
  *fault = ctx->fault;
  return true;
}

bool el0_context_get_timeout(process_ref_t reference,
    el0_context_timeout_t *timeout) {
  unsigned int id = reference.slot;
  if (!timeout)
    return false;
  *timeout = (el0_context_timeout_t){0};
  if (!el0_context_associated(reference) || contexts[id].info.termination !=
      EL0_TERMINATION_EXECUTION_TIMEOUT)
    return false;
  *timeout = contexts[id].timeout;
  return true;
}

// Snapshot only persistent state; never return a private mutable frame.
bool el0_context_get_frame(unsigned int id, exception_frame_t *frame) {
  if (!frame)
    return false;
  *frame = (exception_frame_t){0};
  if (id >= EL0_CONTEXT_COUNT || active ||
      contexts[id].info.state == EL0_CONTEXT_EMPTY)
    return false;
  *frame = contexts[id].saved;
  return true;
}

// Internal assembly callback; active was selected by the foreground caller.
exception_frame_t *el0_context_enter(exception_frame_t *kernel) {
  el0_slot_t *ctx = active;
  if (!ctx || !ownership_valid((unsigned int)(ctx - contexts)) ||
      mmu_current_root() != ctx->space->space->root_physical)
    exception_panic(4, 0, (uintptr_t)el0_context_enter, 0, 5);
  ctx->info.entered_root = mmu_current_root();
  if (ctx->info.state == EL0_CONTEXT_READY) {
    ctx->info.expected_daif = kernel->spsr & 0x3c0U;
    ctx->saved.spsr |= ctx->info.expected_daif;
  }
  kernel_return = kernel;
  ctx->info.state = EL0_CONTEXT_RUNNING;
  ctx->info.resumptions++;
  if (ctx->info.workload == EL0_WORKLOAD_APPLICATION &&
      !execution_watchdog_arm((unsigned int)(ctx - contexts),
          ctx->info.instance, ctx->info.resumptions))
    exception_panic(4, 0, (uintptr_t)el0_context_enter, 0, 5);
  return &ctx->saved;
}

bool el0_context_capture_execution(const exception_frame_t *frame,
    execution_evidence_t *e) {
  el0_slot_t *ctx = active;
  if (!frame || !e || !ctx || !kernel_return ||
      ctx->info.state != EL0_CONTEXT_RUNNING || (frame->spsr & 0x1fU) ||
      !ownership_valid((unsigned int)(ctx - contexts)) ||
      mmu_current_root() != ctx->space->space->root_physical) return false;
  *e = (execution_evidence_t){
      .owner = EXECUTION_OWNER_PROCESS,
      .process = {(unsigned int)(ctx - contexts), ctx->info.instance},
      .workload = ctx->info.workload, .entry = ctx->info.resumptions,
      .image_available = ctx->info.workload == EL0_WORKLOAD_APPLICATION};
  execution_evidence_capture(e, ctx->space, frame);
  return e->captured;
}

bool el0_context_handle_exception(exception_frame_t *frame) {
  el0_slot_t *ctx = active;
  if (!ctx || ctx->info.state != EL0_CONTEXT_RUNNING || !kernel_return ||
      frame->vector != 8U || (frame->spsr & 0x1fU) != 0U)
    return false;

  if (mmu_current_root() != ctx->space->space->root_physical)
    return false;

  // SError is a system failure even with an inconsistent sync vector.
  if (((frame->esr >> 26) & 0x3fU) == 0x2fU)
    return false;
  if (ctx->info.workload == EL0_WORKLOAD_APPLICATION)
    execution_watchdog_leave((unsigned int)(ctx - contexts),
        ctx->info.instance, ctx->info.resumptions);

  // General ABI admission has no diagnostic PC/site policy. All ownership
  // checks precede it. Exact EC + IL + immediate; no operation runs here.
  bool syscall = frame->esr == ((0x15ULL << 26) | (1ULL << 25) |
      SYSCALL_SVC);
  el0_context_trap_t action = EL0_CONTEXT_TRAP_FAULT;
#if ORGOS_DEVELOPMENT
  if (!syscall) action = el0_context_classify_svc(ctx->info.workload, frame);
#endif
  bool yield = action == EL0_CONTEXT_TRAP_YIELD;
  bool exit = action == EL0_CONTEXT_TRAP_EXIT;
  ctx->info.trapped_root = mmu_current_root();
  ctx->saved = *frame;
  if (syscall) {
    ctx->info.state = EL0_CONTEXT_SYSCALL;
  } else if (yield || exit) {
    ctx->info.state = yield ? EL0_CONTEXT_YIELDED : EL0_CONTEXT_EXITED;
    if (yield)
      ctx->info.yields++;
    ctx->info.result = frame->x[0];
    if (exit) {
      ctx->info.completion_reason = EL0_COMPLETION_DIAGNOSTIC;
      terminate(ctx, EL0_TERMINATION_EXIT);
    }
  } else {
    // Ownership is established by RUNNING + live kernel continuation +
    // vector 8 + saved EL0t, not by the user PC, SP, or an expected site.
    // Keep the faulting PC unchanged for diagnosis; never return to it.
    ctx->fault.frame = *frame;
    ctx->fault.far_valid = fault_far_valid(frame->esr);
    if (!el0_context_capture_execution(frame, &ctx->fault.evidence))
      return false;
    ctx->info.state = EL0_CONTEXT_FAULTED;
    terminate(ctx, EL0_TERMINATION_FAULT);
  }
  // Restore the established kernel environment before returning from the
  // owned synchronous exception. A restoration failure is a kernel fault.
  if (!mmu_restore_kernel_space())
    return false;
  const mmu_address_space_t *kernel = mmu_kernel_address_space();
  ctx->info.restored_root = mmu_current_root();
  if (!kernel || ctx->info.restored_root != kernel->root_physical)
    return false;
  ctx->info.address_space_ok =
      ctx->info.entered_root == ctx->info.address_space_root &&
      ctx->info.trapped_root == ctx->info.address_space_root &&
      ctx->info.entered_root != ctx->info.restored_root;
  // The EL1 PC, mode, GPRs and original SP_EL0 come only from trusted
  // storage for this switch. Never retain that stack pointer after return.
  if (ctx->info.state == EL0_CONTEXT_FAULTED)
    execution_evidence_finalize(&ctx->fault.evidence, kernel_return);
  *frame = *kernel_return;
  kernel_return = NULL;
  active = NULL;
  return true;
}

bool el0_context_handle_interrupt(exception_frame_t *frame,
    exception_frame_t *expected_continuation) {
  execution_watchdog_event_t event;
  if (!execution_watchdog_take(&event))
    return false;
  el0_slot_t *ctx = active;
  if (!frame || !expected_continuation || !ctx || !kernel_return ||
      frame->vector != 9U ||
      (frame->spsr & 0x1fU) || ctx->info.state != EL0_CONTEXT_RUNNING ||
      ctx->info.workload != EL0_WORKLOAD_APPLICATION ||
      event.context_id != (unsigned int)(ctx - contexts) ||
      event.instance != ctx->info.instance ||
      event.entry != ctx->info.resumptions)
    return false; // Stale/unowned timer notification cannot redirect EL1.
  if (!ownership_valid(event.context_id) ||
      mmu_current_root() != ctx->space->space->root_physical ||
      (kernel_return->spsr & 0x1fU) != 5U)
    exception_panic(frame->vector, frame->esr, frame->elr,
        frame->far, frame->spsr);
  if (!el0_context_capture_execution(frame, &ctx->timeout.evidence))
    exception_panic(frame->vector, frame->esr, frame->elr,
        frame->far, frame->spsr);
  ctx->saved = *frame;
  ctx->timeout.interrupted = *frame;
  ctx->timeout.execution = event;
  ctx->info.trapped_root = mmu_current_root();
  ctx->info.state = EL0_CONTEXT_INTERRUPTED;
  if (!mmu_restore_kernel_space())
    exception_panic(frame->vector, frame->esr, frame->elr,
        frame->far, frame->spsr);
  ctx->info.restored_root = mmu_current_root();
  const mmu_address_space_t *idle = mmu_kernel_address_space();
  if (!idle || ctx->info.restored_root != idle->root_physical)
    exception_panic(frame->vector, frame->esr, frame->elr,
        frame->far, frame->spsr);
  ctx->info.address_space_ok = ctx->info.entered_root ==
      ctx->info.address_space_root && ctx->info.trapped_root ==
      ctx->info.entered_root && ctx->info.restored_root != ctx->info.entered_root;
  // Same full trusted continuation as synchronous return. Original IRQ
  // state is retained separately; no synchronous syndrome is fabricated.
  execution_evidence_finalize(&ctx->timeout.evidence, kernel_return);
  *expected_continuation = *kernel_return;
  *frame = *kernel_return;
  kernel_return = NULL;
  active = NULL;
  return true;
}

bool el0_context_resume(process_ref_t reference) {
  unsigned int id = reference.slot;
  if (!el0_context_associated(reference))
    return false;
  if (id >= EL0_CONTEXT_COUNT || active || kernel_return || servicing)
    return false;
  el0_slot_t *ctx = &contexts[id];
  if ((ctx->info.state != EL0_CONTEXT_READY &&
       ctx->info.state != EL0_CONTEXT_YIELDED) || ctx->info.kernel_failures)
    return false;
  if (ctx->info.workload == EL0_WORKLOAD_APPLICATION &&
      (!execution_watchdog_ready() || !execution_timer_irqs_enabled() ||
       (ctx->saved.spsr & 0x80U) || ctx->info.resumptions == UINT64_MAX))
    return false;
  if (!ownership_valid(id) ||
      !mmu_activate_address_space(ctx->space->space))
    return false;
  // The fixed provisioner still supplies two spaces. Explicitly enumerate
  // other owners; the probe never infers ownership from a PA or binary ID.
  for (unsigned int peer = 0; peer < EL0_CONTEXT_COUNT; peer++) {
    if (peer == id) continue;
    if (!el0_stack_probe(ctx->space, mmu_context_user_space(peer),
            &ctx->info.stack_mapping)) {
      if (!mmu_restore_kernel_space())
        exception_panic(4, 0, ctx->saved.elr, 0, 5);
      return false;
    }
  }
  active = ctx;
  ctx->info.kernel_failures |= el0_context_switch();
  if (ctx->info.state == EL0_CONTEXT_INTERRUPTED)
    ctx->timeout.continued_at = execution_timer_now();
  if (ctx->info.workload == EL0_WORKLOAD_APPLICATION)
    execution_watchdog_leave(id, ctx->info.instance, ctx->info.resumptions);
  // Defensive restoration also covers an assembly return probe failure.
  if (!mmu_restore_kernel_space())
    exception_panic(4, 0, ctx->saved.elr, 0, 5);
  kernel_return = NULL;
  active = NULL;
  if (ctx->info.state == EL0_CONTEXT_INTERRUPTED) {
    // Current policy terminates. Interruption above only saved state and
    // restored the continuation; it does not require a fatal application.
    ctx->info.state = EL0_CONTEXT_EXITED;
    terminate(ctx, EL0_TERMINATION_EXECUTION_TIMEOUT);
  }
  if (ctx->info.kernel_failures && ctx->info.lifetime == EL0_INSTANCE_LIVE) {
    ctx->info.state = EL0_CONTEXT_EXITED;
    terminate(ctx, EL0_TERMINATION_TRUSTED);
  }
  return true;
}

bool el0_context_space_attached(const user_space_t *space) {
  if (!space) return false;
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++)
    if (contexts[id].info.instance && contexts[id].space == space)
      return true;
  return false;
}
