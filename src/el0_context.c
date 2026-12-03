#include "el0_context.h"
#include "el0_context_policy.h"
#include "el0_test.h"
#include "mmu.h"
#include "string.h"
#include "syscall_abi.h"
#include "application_image.h"

extern char __el0_text_start[], __el0_text_end[];
extern uint64_t el0_context_switch(void);

// Persistent execution ownership, with no pointer into a transition stack.
typedef struct {
  const mmu_address_space_t *space;
  exception_frame_t saved;
  el0_context_info_t info;
} el0_slot_t;
static el0_slot_t contexts[EL0_CONTEXT_COUNT];
static uint64_t last_instance; // Never reused, including after reset.

// Borrowed only for the single explicit foreground transition.
static el0_slot_t *active;
static exception_frame_t *kernel_return;
// Foreground-only service ownership, never a borrowed stack/frame pointer.
static el0_slot_t *servicing;

bool el0_context_owns_stack(unsigned int id) {
  if (id >= EL0_CONTEXT_COUNT)
    return false;
  el0_context_state_t state = contexts[id].info.state;
  return state == EL0_CONTEXT_READY || state == EL0_CONTEXT_RUNNING ||
      state == EL0_CONTEXT_YIELDED || state == EL0_CONTEXT_FAULTED ||
      state == EL0_CONTEXT_SYSCALL;
}

bool el0_context_user_memory_ready(unsigned int id) {
  if (id >= EL0_CONTEXT_COUNT || active || kernel_return ||
      el0_test_active() || !mmu_enabled() || !mmu_user_mappings_ready())
    return false;
  const el0_slot_t *ctx = &contexts[id];
  const mmu_address_space_t *space = mmu_context_address_space(id);
  const mmu_address_space_t *kernel = mmu_kernel_address_space();
  return (ctx->info.state == EL0_CONTEXT_READY ||
          ctx->info.state == EL0_CONTEXT_YIELDED ||
          ctx->info.state == EL0_CONTEXT_SYSCALL) &&
      space && kernel && ctx->space == space &&
      space->state == MMU_SPACE_SEALED &&
      ctx->info.address_space_root == space->root_physical &&
      ctx->info.physical_stack == el0_stack_physical(id) &&
      ctx->info.virtual_stack == EL0_STACK_VA &&
      mmu_current_root() == kernel->root_physical;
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
  if (!el0_context_syscall_owned(id))
    return false;
  el0_slot_t *ctx = &contexts[id];
  ctx->saved.x[0] = (uint64_t)status;
  ctx->saved.x[1] = status ? 0 : result;
  ctx->info.state = EL0_CONTEXT_YIELDED;
  servicing = NULL;
  return true;
}

static bool initial_state_valid(const exception_frame_t *frame) {
  return frame && (frame->elr & 3U) == 0U &&
      frame->elr >= (uintptr_t)__el0_text_start &&
      frame->elr < (uintptr_t)__el0_text_end &&
      frame->sp == frame->sp_el0 && (frame->sp & 15U) == 0U &&
      frame->sp >= EL0_STACK_VA && frame->sp <= EL0_STACK_TOP &&
      (frame->spsr & ~0xf0000000ULL) == 0U;
}

bool el0_context_start(unsigned int id, const exception_frame_t *initial) {
  if (id >= EL0_CONTEXT_COUNT || active || servicing ||
      last_instance == UINT64_MAX || el0_context_owns_stack(id) ||
      el0_test_active() || !mmu_enabled() || !mmu_user_mappings_ready() ||
      !initial_state_valid(initial))
    return false;
  const mmu_address_space_t *space = mmu_context_address_space(id);
  const mmu_address_space_t *kernel = mmu_kernel_address_space();
  paddr_t physical = el0_stack_physical(id);
  if (!space || !kernel || physical == UINT64_MAX ||
      mmu_current_root() != kernel->root_physical)
    return false;

  el0_slot_t *ctx = &contexts[id];
  ctx->space = space;
  ctx->saved = *initial;
  // Clearing owned backing is execution setup, not workload initialization.
  memset(el0_stack_backing(id), 0, EL0_STACK_TOP - EL0_STACK_VA);
  memset(application_data_backing(id), 0,
         EL0_APP_DATA_TOP - EL0_APP_DATA_VA);
  ctx->info = (el0_context_info_t){
    .state = EL0_CONTEXT_READY, .instance = ++last_instance,
    .virtual_stack = EL0_STACK_VA,
    .physical_stack = physical, .address_space_root = space->root_physical
  };
  return true;
}

bool el0_context_reset(unsigned int id) {
  if (id >= EL0_CONTEXT_COUNT || active || servicing)
    return false;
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

bool el0_context_get_fault(unsigned int id, el0_context_fault_t *fault) {
  if (!fault)
    return false;
  *fault = (el0_context_fault_t){0};
  if (id >= EL0_CONTEXT_COUNT)
    return false;
  const el0_slot_t *ctx = &contexts[id];
  if (ctx->info.state != EL0_CONTEXT_FAULTED)
    return false;
  fault->context_id = id;
  fault->frame = ctx->saved;
  fault->far_valid = fault_far_valid(ctx->saved.esr);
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
  if (!ctx || mmu_current_root() != ctx->space->root_physical)
    exception_panic(4, 0, (uintptr_t)el0_context_enter, 0, 5);
  ctx->info.entered_root = mmu_current_root();
  if (ctx->info.state == EL0_CONTEXT_READY) {
    ctx->info.expected_daif = kernel->spsr & 0x3c0U;
    ctx->saved.spsr |= ctx->info.expected_daif;
  }
  kernel_return = kernel;
  ctx->info.state = EL0_CONTEXT_RUNNING;
  ctx->info.resumptions++;
  return &ctx->saved;
}

bool el0_context_handle_exception(exception_frame_t *frame) {
  el0_slot_t *ctx = active;
  if (!ctx || ctx->info.state != EL0_CONTEXT_RUNNING || !kernel_return ||
      frame->vector != 8U || (frame->spsr & 0x1fU) != 0U)
    return false;

  if (mmu_current_root() != ctx->space->root_physical)
    return false;

  // SError is a system failure even with an inconsistent sync vector.
  if (((frame->esr >> 26) & 0x3fU) == 0x2fU)
    return false;

  // General ABI admission has no diagnostic PC/site policy. All ownership
  // checks precede it. Exact EC + IL + immediate; no operation runs here.
  bool syscall = frame->esr == ((0x15ULL << 26) | (1ULL << 25) |
      SYSCALL_SVC);
  el0_context_trap_t action = syscall ? EL0_CONTEXT_TRAP_FAULT :
      el0_context_classify_svc(frame);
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
  } else {
    // Ownership is established by RUNNING + live kernel continuation +
    // vector 8 + saved EL0t, not by the user PC, SP, or an expected site.
    // Keep the faulting PC unchanged for diagnosis; never return to it.
    ctx->info.state = EL0_CONTEXT_FAULTED;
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
  *frame = *kernel_return;
  kernel_return = NULL;
  active = NULL;
  return true;
}

bool el0_context_resume(unsigned int id) {
  if (id >= EL0_CONTEXT_COUNT || active || servicing)
    return false;
  el0_slot_t *ctx = &contexts[id];
  if ((ctx->info.state != EL0_CONTEXT_READY &&
       ctx->info.state != EL0_CONTEXT_YIELDED) || ctx->info.kernel_failures)
    return false;
  if (ctx->space != mmu_context_address_space(id) ||
      !mmu_activate_address_space(ctx->space))
    return false;
  if (!el0_stack_probe(ctx->info.physical_stack,
          el0_stack_physical(1U - id), &ctx->info.stack_mapping)) {
    if (!mmu_restore_kernel_space())
      exception_panic(4, 0, ctx->saved.elr, 0, 5);
    return false;
  }
  active = ctx;
  ctx->info.kernel_failures |= el0_context_switch();
  // Defensive restoration also covers an assembly return probe failure.
  if (!mmu_restore_kernel_space())
    exception_panic(4, 0, ctx->saved.elr, 0, 5);
  kernel_return = NULL;
  active = NULL;
  return true;
}
