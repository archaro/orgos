#include "process_limits.h"
#include "el0_context.h"
#include "development_config.h"
#include "el0_context_policy.h"
#include "el0_test.h"
#include "mmu.h"
#include "string.h"
#include "syscall_abi.h"
#include "application_image.h"
#include "kernel_user_code.h"
#include "execution_timer.h"
#include "execution_watchdog_diag.h"
#include "process_space.h"
#include "kernel_roots.h"
#include "kernel_map.h"
#include "foreground_timing.h"
#include "el0_arch_diag.h"
#include "execution_preemption_diag.h"
#include "sleep_deadline.h"
#include "timer.h"
#include "terminal.h"
#include "midi_resources.h"

extern uint64_t el0_context_switch(void);

// Persistent execution ownership, with no pointer into a transition stack.
typedef struct {
  const user_space_t *space;
  user_space_ref_t owner;
  exception_frame_t saved;
  uint64_t tpidr_el0; // Opaque per-instance value; never a kernel pointer.
  el0_context_info_t info;
  uint64_t wait_serial; // Per-instance, never wraps; active kind is in info.
  uint64_t wait_resource, wait_terminal_epoch;
  // The termination kind selects the detail. The original trap/IRQ frame
  // remains in saved; it cannot change after termination.
  execution_evidence_t evidence;
  union {
    bool far_valid;
    struct {
      execution_watchdog_event_t execution;
      uint64_t continued_at;
    } timeout;
  } detail;
} el0_slot_t;
static el0_slot_t contexts[EL0_CONTEXT_COUNT];
static uint64_t last_instance; // Never reused, including after destruction.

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

// One unpublished foreground transaction; this is not retained lifecycle
// state or another allocation ledger. It authorizes exact rollback only.
static struct {
  bool active;
  process_ref_t process;
  user_space_ref_t owner;
} creation;

static void terminate(el0_slot_t *ctx, el0_termination_t reason) {
  // Invalidate the active wait before revocation/reclamation can observe death.
  ctx->info.wait_kind=EL0_WAIT_NONE;
  ctx->info.wait_deadline=0;
  ctx->info.wait_events=0;
  ctx->wait_resource=0; ctx->wait_terminal_epoch=0;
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
      !info->kernel_failures && !info->space_corrupt &&
      (info->state == EL0_CONTEXT_STAGED ||
       info->state == EL0_CONTEXT_READY || info->state == EL0_CONTEXT_RUNNING ||
       info->state == EL0_CONTEXT_YIELDED || info->state == EL0_CONTEXT_SYSCALL ||
       info->state == EL0_CONTEXT_BLOCKED);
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
      (!el0_context_foreground_quiescent() || creation.active))
    return false;
  el0_slot_t *ctx = &contexts[id];
  if (ctx->info.instance != instance ||
      (ctx->info.workload != EL0_WORKLOAD_APPLICATION &&
       ctx->info.workload != EL0_WORKLOAD_DIAGNOSTIC))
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
  const user_space_t *space = user_space_process_space(ctx->owner,
      (process_ref_t){id,ctx->info.instance});
  return !ctx->info.space_corrupt && space && ctx->space == space &&
      ctx->info.instance &&
      ctx->info.address_space_root == space->space->root_physical &&
      ctx->info.physical_stack == space->stack.physical.start &&
      ctx->info.physical_data == space->writable.physical.start &&
      ctx->info.virtual_stack == space->image->stack.start &&
      application_image_valid(space->image) &&
      (ctx->info.workload == EL0_WORKLOAD_DIAGNOSTIC ||
       ctx->info.workload == EL0_WORKLOAD_APPLICATION);
}

// Read-only current ownership observation, never inferred from a slot's PA.
const user_space_t *el0_context_space(process_ref_t reference) {
  return el0_context_associated(reference) && ownership_valid(reference.slot)
      ? contexts[reference.slot].space : NULL;
}
const user_space_t *el0_context_slot_space(unsigned int slot) {
  process_ref_t reference;
  return el0_context_reference(slot,&reference) ?
      el0_context_space(reference) : NULL;
}

bool el0_context_owned_live(process_ref_t reference) {
  const user_space_t *space = el0_context_space(reference);
  return el0_context_live(reference) && space && kernel_user_valid(space);
}

bool el0_context_preparation_ready(process_ref_t reference) {
  if (!el0_context_associated(reference) || creation.active ||
      !el0_context_foreground_quiescent() || !mmu_enabled()) return false;
  const el0_slot_t *ctx = &contexts[reference.slot];
  const mmu_address_space_t *idle = mmu_kernel_address_space();
  return ctx->info.workload == EL0_WORKLOAD_APPLICATION &&
      (ctx->info.state == EL0_CONTEXT_STAGED ||
       ctx->info.state == EL0_CONTEXT_READY ||
       ctx->info.state == EL0_CONTEXT_YIELDED) &&
      el0_context_owned_live(reference) &&
      ctx->space->space->state == MMU_SPACE_SEALED && idle &&
      mmu_current_root() == idle->root_physical && mmu_user_mappings_ready();
}

const user_space_t *el0_context_execution_space(process_ref_t reference,
    user_space_ref_t *owner) {
  const user_space_t *space = el0_context_space(reference);
  if (!owner || !space || !el0_context_live(reference) || creation.active ||
      !el0_context_foreground_quiescent() ||
      (contexts[reference.slot].info.state != EL0_CONTEXT_READY &&
       contexts[reference.slot].info.state != EL0_CONTEXT_YIELDED)) return NULL;
  *owner = contexts[reference.slot].owner;
  return space;
}

bool el0_context_user_memory_ready(unsigned int id) {
  // The existing synchronous service claim pins sealed tables and rejects
  // lifecycle mutation. Recheck live state here; claim boundaries still
  // require the complete topology audit before admission and completion.
  if (id >= EL0_CONTEXT_COUNT || creation.active || active || kernel_return ||
      el0_test_active() || !mmu_enabled() ||
      !(servicing == &contexts[id] ? mmu_user_mappings_live() :
        mmu_user_mappings_ready()))
    return false;
  const el0_slot_t *ctx = &contexts[id];
  const user_space_t *description = ctx->space;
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

static bool syscall_begin(unsigned int id, el0_syscall_request_t *call) {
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

bool el0_context_syscall_begin(unsigned int id, el0_syscall_request_t *call) {
  foreground_timing_token_t timing=foreground_timing_begin();
  bool begun=syscall_begin(id,call);
  foreground_timing_end(FOREGROUND_CLAIM,timing);
  return begun;
}

bool el0_context_syscall_owned(unsigned int id) {
  return id < EL0_CONTEXT_COUNT && servicing == &contexts[id] &&
      contexts[id].info.state == EL0_CONTEXT_SYSCALL &&
      el0_context_user_memory_ready(id);
}

bool el0_context_application_claim(unsigned int id,process_ref_t *process) {
  if (process) *process=(process_ref_t){0};
  if (id>=EL0_CONTEXT_COUNT ||
      contexts[id].info.workload!=EL0_WORKLOAD_APPLICATION ||
      !el0_context_instance_live(id,contexts[id].info.instance) ||
      !el0_context_syscall_owned(id)) return false;
  if (process) *process=(process_ref_t){id,contexts[id].info.instance};
  return true;
}

static void syscall_complete(el0_slot_t *ctx, int64_t status, uint64_t result) {
  ctx->saved.x[0] = (uint64_t)status;
  ctx->saved.x[1] = status ? 0 : result;
  ctx->info.state = EL0_CONTEXT_YIELDED;
  servicing = NULL;
}
bool el0_context_syscall_complete(unsigned int id, int64_t status,
    uint64_t result) {
  if (!el0_context_syscall_owned(id) || !mmu_user_mappings_ready()) return false;
  syscall_complete(&contexts[id],status,result);
  return true;
}

// Pure observations: readiness never consumes input or advances native I/O.
static uint64_t wait_result(const el0_slot_t *ctx,process_ref_t p,uint64_t now) {
  uint64_t selected=ctx->info.wait_events, result=0;
  bool ready=false, failed=false;
  if (selected & SYSCALL_WAIT_TERMINAL) {
    if (!terminal_wait_ready(p,ctx->wait_terminal_epoch,&ready))
      result|=SYSCALL_WAIT_TERMINAL_LOST;
    else if (ready) result|=SYSCALL_WAIT_TERMINAL;
  }
  if (selected & SYSCALL_WAIT_MIDI) {
    midi_resources_wait_ready(p,ctx->wait_resource,&ready,&failed);
    if (ready) result|=SYSCALL_WAIT_MIDI;
    if (failed) result|=SYSCALL_WAIT_MIDI_FAILED;
  }
  if ((selected & SYSCALL_WAIT_DEADLINE) &&
      sleep_deadline(now,ctx->info.wait_deadline)==SLEEP_REACHED)
    result|=SYSCALL_WAIT_DEADLINE;
  return result;
}
static void wait_clear(el0_slot_t *ctx) {
  ctx->info.wait_kind=EL0_WAIT_NONE;
  ctx->info.wait_events=0; ctx->info.wait_deadline=0;
  ctx->wait_resource=0; ctx->wait_terminal_epoch=0;
}
// No claim or direct entry: exact process and non-reusing wait identity only.
static bool wait_complete(process_ref_t p,uint64_t serial,uint64_t result) {
  if (!el0_context_associated(p) || !el0_context_live(p)) return false;
  el0_slot_t *ctx=&contexts[p.slot];
  if (ctx->info.workload!=EL0_WORKLOAD_APPLICATION ||
      ctx->info.state!=EL0_CONTEXT_BLOCKED || !serial || ctx->wait_serial!=serial ||
      !ctx->info.wait_kind || !result || !ownership_valid(p.slot)) return false;
  ctx->saved.x[0]=SYSCALL_OK;
  ctx->saved.x[1]=ctx->info.wait_kind==EL0_WAIT_DEADLINE ? 0 : result;
  wait_clear(ctx); ctx->info.state=EL0_CONTEXT_YIELDED;
  return true;
}
static bool syscall_wait(process_ref_t p,el0_wait_kind_t kind,uint64_t events,
    uint64_t resource,uint64_t deadline) {
  if (!el0_context_associated(p) || !el0_context_syscall_owned(p.slot) ||
      contexts[p.slot].info.workload!=EL0_WORKLOAD_APPLICATION ||
      !mmu_user_mappings_ready()) return false;
  el0_slot_t *ctx=&contexts[p.slot];
  int64_t status=SYSCALL_OK;
  uint64_t epoch=0;
  if (!events || (events & ~SYSCALL_WAIT_SELECTION) ||
      ((events & SYSCALL_WAIT_MIDI) ? !resource : resource!=0) ||
      (!(events & SYSCALL_WAIT_DEADLINE) && deadline)) status=SYSCALL_EINVAL;
  else if ((events & SYSCALL_WAIT_DEADLINE) &&
      sleep_deadline(timer_uptime_us(),deadline)==SLEEP_AMBIGUOUS) status=SYSCALL_EINVAL;
  else if ((events & SYSCALL_WAIT_TERMINAL) && !terminal_wait_enrol(p,&epoch))
    status=SYSCALL_EACCES;
  else if (events & SYSCALL_WAIT_MIDI) status=midi_resources_wait_enrol(p,resource);
  if (status) { syscall_complete(ctx,status,0); return true; }
  ctx->info.wait_kind=kind; ctx->info.wait_events=events;
  ctx->info.wait_deadline=deadline;
  ctx->wait_resource=resource; ctx->wait_terminal_epoch=epoch;
  uint64_t result=wait_result(ctx,p,timer_uptime_us());
  if (result) {
    wait_clear(ctx);
    syscall_complete(ctx,SYSCALL_OK,kind==EL0_WAIT_DEADLINE ? 0 : result);
    return true;
  }
  if (ctx->wait_serial==UINT64_MAX) {
    wait_clear(ctx); syscall_complete(ctx,SYSCALL_ENOBUFS,0); return true;
  }
  ctx->wait_serial++;
  ctx->info.state=EL0_CONTEXT_BLOCKED;
  if (ctx->info.wait_blocks!=UINT64_MAX) ctx->info.wait_blocks++;
  servicing=NULL;
  // IRQs may publish UART input between the first check and publication.
  // Recheck after release; level predicates remain true until normal reads.
  result=wait_result(ctx,p,timer_uptime_us());
  return !result || wait_complete(p,ctx->wait_serial,result);
}
bool el0_context_syscall_sleep(process_ref_t p,uint64_t deadline) {
  return syscall_wait(p,EL0_WAIT_DEADLINE,SYSCALL_WAIT_DEADLINE,0,deadline);
}
bool el0_context_syscall_wait(process_ref_t p,uint64_t events,uint64_t resource,uint64_t deadline) {
  return syscall_wait(p,EL0_WAIT_EVENTS,events,resource,deadline);
}
bool el0_context_deadlines_step(void) {
  if (!el0_context_dispatch_quiescent()) return true;
  const mmu_address_space_t *idle=mmu_kernel_address_space();
  if (!idle || mmu_current_root()!=idle->root_physical) return false;
  uint64_t now=timer_uptime_us();
  bool audited=false;
  for (unsigned int slot=0;slot<PROCESS_CAPACITY;slot++) {
    el0_slot_t *ctx=&contexts[slot];
    if (ctx->info.state!=EL0_CONTEXT_BLOCKED) continue;
    if ((ctx->info.wait_kind!=EL0_WAIT_DEADLINE && ctx->info.wait_kind!=EL0_WAIT_EVENTS) ||
        !ctx->wait_serial || !ctx->info.wait_events) return false;
    if ((ctx->info.wait_events & SYSCALL_WAIT_DEADLINE) &&
        sleep_deadline(now,ctx->info.wait_deadline)==SLEEP_AMBIGUOUS) return false;
    process_ref_t p={slot,ctx->info.instance};
    uint64_t result=wait_result(ctx,p,now);
    if (!result) continue;
    if (!audited && !mmu_user_mappings_ready()) return false;
    audited=true;
    if (!wait_complete(p,ctx->wait_serial,result)) return false;
  }
  return true;
}
uint64_t el0_context_idle_delay_us(uint64_t cap_us) {
  uint64_t now=timer_uptime_us(), nearest=0, distance=0;
  bool found=false;
  for (unsigned int slot=0;slot<PROCESS_CAPACITY;slot++) {
    const el0_slot_t *ctx=&contexts[slot];
    if (ctx->info.state==EL0_CONTEXT_BLOCKED && ctx->info.wait_kind==EL0_WAIT_EVENTS &&
        wait_result(ctx,(process_ref_t){slot,ctx->info.instance},now)) return 0;
    if (ctx->info.state!=EL0_CONTEXT_BLOCKED || !(ctx->info.wait_events & SYSCALL_WAIT_DEADLINE))
      continue;
    uint64_t deadline=ctx->info.wait_deadline;
    if (sleep_deadline(now,deadline)!=SLEEP_FUTURE) return 0;
    uint64_t ahead=deadline-now;
    if (!found || ahead<distance) { nearest=deadline; distance=ahead; found=true; }
  }
  if (!found) return cap_us;
  // Recheck after the scan: foreground work must not turn a due deadline
  // into another full service-interval delay.
  now=timer_uptime_us();
  if (sleep_deadline(now,nearest)!=SLEEP_FUTURE) return 0;
  uint64_t ahead=nearest-now;
  return ahead<cap_us ? ahead : cap_us;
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

static process_result_t create(unsigned int id, const application_t *application,
    const exception_frame_t *initial, el0_workload_t workload,
    unsigned int fixture, execution_policy_t policy, process_ref_t *created) {
  if (!application_catalogue_contains(application) ||
      id >= EL0_CONTEXT_COUNT || !el0_context_empty(id) || creation.active ||
      !el0_context_foreground_quiescent() ||
      (!ORGOS_DEVELOPMENT &&
       (workload != EL0_WORKLOAD_APPLICATION || fixture)) ||
      fixture > 6 + EL0_ARCH_FAULT_COUNT ||
      (workload == EL0_WORKLOAD_DIAGNOSTIC && !initial))
    return PROCESS_REJECTED;
  if (last_instance == UINT64_MAX || !mmu_enabled() ||
      (workload == EL0_WORKLOAD_APPLICATION &&
       (!execution_watchdog_ready() || !execution_timer_irqs_enabled())))
    return PROCESS_UNAVAILABLE;
  const mmu_address_space_t *idle = mmu_kernel_address_space();
  if (!idle || mmu_current_root() != idle->root_physical)
    return PROCESS_REJECTED;
  if (!mmu_user_mappings_ready()) return PROCESS_CORRUPT;
  // Copy diagnostic input before allocating/reusing any private physical page.
  exception_frame_t prepared = initial ? *initial : (exception_frame_t){0};
  creation.active = true;
  creation.process = (process_ref_t){id,last_instance+1};
  creation.owner = (user_space_ref_t){0};
  user_space_result_t result = user_space_create(application,workload == EL0_WORKLOAD_APPLICATION ?
      USER_SPACE_APPLICATION : USER_SPACE_DIAGNOSTIC,&creation.owner);
  const user_space_t *description = NULL;
  bool attached = false;
  if (result != USER_SPACE_OK) goto done;
  if (!user_space_attach(creation.owner,creation.process,&description)) {
    result = USER_SPACE_FAILED; goto rollback;
  }
  attached = true;
  paddr_t checked;
  if (!description || !kernel_user_valid(description)) {
    result = USER_SPACE_CORRUPT; goto rollback;
  }
  const application_image_t *image = description->image;
  if (workload == EL0_WORKLOAD_APPLICATION) {
    prepared = (exception_frame_t){.elr=image->entry,
        .sp=image->stack.end,.sp_el0=image->stack.end};
#if ORGOS_DEVELOPMENT
    if (fixture) {
      extern const char execution_watchdog_spin[], syscall_diag_bad_fault[];
      extern const char console_completion_fixture[];
      extern const char el0_arch_thread[], el0_arch_faults[];
      extern const char execution_preemption_compute[];
      extern const char execution_sleep_program[];
      prepared.elr = (uintptr_t)(fixture == 1 ? execution_watchdog_spin :
          fixture == 2 ? syscall_diag_bad_fault :
          fixture == 3 ? console_completion_fixture :
          fixture == 4 ? el0_arch_thread :
          fixture == 5+EL0_ARCH_FAULT_COUNT ? execution_preemption_compute :
          fixture == 6+EL0_ARCH_FAULT_COUNT ? execution_sleep_program :
          el0_arch_faults + (fixture-5)*16);
    }
#endif
    if (!application_image_valid(image) ||
        !kernel_user_instruction_valid(description,prepared.elr,&checked) ||
        (prepared.sp & 15U)) {
      result = USER_SPACE_FAILED; goto rollback;
    }
  } else {
    if (!initial_state_valid(description,&prepared) ||
        !kernel_user_instruction_valid(description,prepared.elr,&checked)) {
      result = USER_SPACE_FAILED; goto rollback;
    }
    // The factory selected the distinct zero-data diagnostic contract;
    // no repeat scrub or template copy is needed here.
  }
  if (!user_space_process_space(creation.owner,creation.process) ||
      !kernel_user_valid(description) || !mmu_user_mappings_ready()) {
    result = USER_SPACE_CORRUPT; goto rollback;
  }
  // No fallible preparation after this publication. IRQ observers cannot
  // observe a partially copied process record or consume a provisional PID.
  uint64_t flags = kernel_root_lock();
  contexts[id] = (el0_slot_t){.owner=creation.owner,.space=description,
      .saved=prepared,.info={.state=workload == EL0_WORKLOAD_APPLICATION ?
          EL0_CONTEXT_STAGED : EL0_CONTEXT_READY,.workload=workload,
        .instance=creation.process.instance,.lifetime=EL0_INSTANCE_LIVE,
        .reclamation=INSTANCE_RECLAIM_NONE,.virtual_stack=image->stack.start,
        .physical_stack=description->stack.physical.start,
        .physical_data=description->writable.physical.start,
        .address_space_root=description->space->root_physical}};
  execution_account_init(&contexts[id].info.execution,policy);
  last_instance = creation.process.instance;
  if (created) *created = creation.process;
  kernel_root_unlock(flags);
  goto done;
rollback: {
    user_space_result_t released = attached ?
        user_space_destroy_process(creation.owner,creation.process) :
        user_space_destroy(creation.owner);
    if (released != USER_SPACE_OK) {
      // An uncertain candidate can never be reused or reported as EMPTY.
      contexts[id] = (el0_slot_t){.owner=creation.owner,.space=description,
          .info={.state=EL0_CONTEXT_QUARANTINED,
              .space_corrupt=true}};
      result = USER_SPACE_CORRUPT;
    }
  }
done:
  creation.active = false;
  return (process_result_t)result;
}

#if ORGOS_DEVELOPMENT
process_result_t el0_context_create_diagnostic(unsigned int slot,
    const application_t *application,
    const exception_frame_t *initial, process_ref_t *created) {
  return create(slot,application,initial,EL0_WORKLOAD_DIAGNOSTIC,0,EXECUTION_FATAL_DIAGNOSTIC,created);
}
#endif
process_result_t el0_context_create_application(unsigned int slot,
    const application_t *application,
    process_ref_t *created) {
  foreground_timing_token_t timing = foreground_timing_begin();
  process_result_t result = create(slot,application,NULL,EL0_WORKLOAD_APPLICATION,0,EXECUTION_ORDINARY,created);
  foreground_timing_end(FOREGROUND_CREATE,timing);
  return result;
}

bool el0_context_set_execution_policy(process_ref_t reference, execution_policy_t policy) {
  if (policy>EXECUTION_FATAL_DIAGNOSTIC || !el0_context_associated(reference) ||
      !el0_context_dispatch_quiescent()) return false;
  el0_slot_t *ctx=&contexts[reference.slot];
  const mmu_address_space_t *idle=mmu_kernel_address_space();
  if (ctx->info.workload!=EL0_WORKLOAD_APPLICATION ||
      ctx->info.state!=EL0_CONTEXT_STAGED || !el0_context_live(reference) ||
      !idle || mmu_current_root()!=idle->root_physical ||
      !user_space_process_associated(ctx->owner,reference,ctx->space)) return false;
  execution_account_init(&ctx->info.execution,policy);
  return true;
}
process_result_t el0_context_launch(process_ref_t reference) {
  if (!el0_context_associated(reference) || creation.active ||
      !el0_context_foreground_quiescent() || user_space_borrows_active())
    return PROCESS_REJECTED;
  el0_slot_t *ctx = &contexts[reference.slot];
  if (ctx->info.workload != EL0_WORKLOAD_APPLICATION ||
      ctx->info.lifetime != EL0_INSTANCE_LIVE ||
      ctx->info.state != EL0_CONTEXT_STAGED || ctx->info.kernel_failures)
    return PROCESS_REJECTED;
  const mmu_address_space_t *idle = mmu_kernel_address_space();
  if (!idle || mmu_current_root() != idle->root_physical)
    return PROCESS_REJECTED;
  if (!mmu_enabled() || !execution_watchdog_ready() ||
      !execution_timer_irqs_enabled()) return PROCESS_UNAVAILABLE;
  if (!ownership_valid(reference.slot) || !mmu_user_mappings_ready() ||
      !kernel_user_valid(ctx->space) ||
      ctx->space->space->state != MMU_SPACE_SEALED)
    return PROCESS_CORRUPT;
  const exception_frame_t *frame = &ctx->saved;
  paddr_t checked;
  if (ctx->info.resumptions || frame->spsr || (frame->elr & 3U) ||
      frame->sp != ctx->space->image->stack.end ||
      frame->sp_el0 != frame->sp || (frame->sp & 15U) ||
      !kernel_user_instruction_valid(ctx->space,frame->elr,&checked))
    return PROCESS_REJECTED;
  // All fallible checks precede the sole publication. No user state changes.
  uint64_t flags = kernel_root_lock();
  ctx->info.state = EL0_CONTEXT_READY;
  kernel_root_unlock(flags);
  return PROCESS_OK;
}
#if ORGOS_DEVELOPMENT
process_result_t el0_context_create_fatal_application(unsigned int slot,
    const application_t *application, process_ref_t *created) {
  return create(slot,application,NULL,EL0_WORKLOAD_APPLICATION,0,EXECUTION_FATAL_DIAGNOSTIC,created);
}
process_result_t el0_context_create_preemption_fixture(unsigned int slot,
    const application_t *application, process_ref_t *created) {
  return create(slot,application,NULL,EL0_WORKLOAD_APPLICATION,5+EL0_ARCH_FAULT_COUNT,
      EXECUTION_ORDINARY,created);
}
process_result_t el0_context_create_sleep_fixture(unsigned int slot,
    const application_t *application, process_ref_t *created) {
  return create(slot,application,NULL,EL0_WORKLOAD_APPLICATION,6+EL0_ARCH_FAULT_COUNT,
      EXECUTION_SUPERVISED,created);
}
process_result_t el0_context_create_arch_fixture(unsigned int slot,
    const application_t *application, unsigned int test, process_ref_t *created) {
  if (test > EL0_ARCH_FAULT_COUNT) return PROCESS_REJECTED;
  return create(slot,application,NULL,EL0_WORKLOAD_APPLICATION,4+test,EXECUTION_FATAL_DIAGNOSTIC,created);
}
bool el0_context_arch_tp(process_ref_t process, uint64_t *value) {
  if (!value || !el0_context_associated(process) ||
      !el0_context_foreground_quiescent()) return false;
  *value = contexts[process.slot].tpidr_el0;
  return true;
}
process_result_t el0_context_create_watchdog_fixture(unsigned int slot,
    const application_t *application,
    process_ref_t *created) {
  return create(slot,application,NULL,EL0_WORKLOAD_APPLICATION,1,EXECUTION_FATAL_DIAGNOSTIC,created);
}
process_result_t el0_context_create_console_fault_fixture(unsigned int slot,
    const application_t *application,
    process_ref_t *created) {
  return create(slot,application,NULL,EL0_WORKLOAD_APPLICATION,2,EXECUTION_FATAL_DIAGNOSTIC,created);
}
process_result_t el0_context_create_console_completion_fixture(unsigned int slot,
    const application_t *application,
    process_ref_t *created) {
  return create(slot,application,NULL,EL0_WORKLOAD_APPLICATION,3,EXECUTION_FATAL_DIAGNOSTIC,created);
}
#endif

bool el0_context_release_space(process_ref_t process, user_space_ref_t owner) {
  if (!process.instance || process.slot >= EL0_CONTEXT_COUNT ||
      !el0_context_foreground_quiescent()) return false;
  if (creation.active && el0_context_empty(process.slot))
    return process.slot == creation.process.slot &&
        process.instance == creation.process.instance &&
        owner.slot == creation.owner.slot &&
        owner.generation == creation.owner.generation;
  if (!el0_context_associated(process)) return false;
  const el0_slot_t *ctx = &contexts[process.slot];
  const mmu_address_space_t *idle = mmu_kernel_address_space();
  return !creation.active && !ctx->info.space_corrupt &&
      ctx->owner.slot == owner.slot && ctx->owner.generation == owner.generation &&
      ctx->info.lifetime == EL0_INSTANCE_TERMINATED &&
      ctx->info.reclamation == INSTANCE_RECLAIM_COMPLETE &&
      instance_resources_status(process.slot,process.instance) ==
          INSTANCE_RECLAIM_COMPLETE &&
      ctx->info.state != EL0_CONTEXT_RUNNING &&
      ctx->info.state != EL0_CONTEXT_INTERRUPTED &&
      (!ctx->evidence.captured || ctx->evidence.finalized) &&
      idle && mmu_current_root() == idle->root_physical;
}

process_result_t el0_context_destroy(process_ref_t reference) {
  if (!el0_context_associated(reference)) return PROCESS_REJECTED;
  el0_slot_t *ctx = &contexts[reference.slot];
  if (ctx->info.space_corrupt) return PROCESS_CORRUPT;
  if (!el0_context_release_space(reference,ctx->owner)) return PROCESS_REJECTED;
  if (!ownership_valid(reference.slot)) {
    ctx->info.space_corrupt = true; return PROCESS_CORRUPT;
  }
  foreground_timing_token_t timing = foreground_timing_begin();
  user_space_result_t result = user_space_destroy_process(ctx->owner,reference);
  if (result == USER_SPACE_OK) {
    uint64_t flags = kernel_root_lock();
    *ctx = (el0_slot_t){0};
    kernel_root_unlock(flags);
  } else if (result == USER_SPACE_CORRUPT) ctx->info.space_corrupt = true;
  foreground_timing_end(FOREGROUND_DESTROY,timing);
  return (process_result_t)result;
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
  *fault = (el0_context_fault_t){.frame=ctx->saved,
      .far_valid=ctx->detail.far_valid,.evidence=ctx->evidence};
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
  const el0_slot_t *ctx = &contexts[id];
  *timeout = (el0_context_timeout_t){.interrupted=ctx->saved,
      .execution=ctx->detail.timeout.execution,.evidence=ctx->evidence,
      .continued_at=ctx->detail.timeout.continued_at};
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
exception_frame_t *el0_context_enter(exception_frame_t *kernel,
    uint64_t *user_tp) {
  el0_slot_t *ctx = active;
  if (!ctx || !ownership_valid((unsigned int)(ctx - contexts)) ||
      mmu_current_root() != ctx->space->space->root_physical)
    exception_panic(4, 0, (uintptr_t)el0_context_enter, 0, 5);
  ctx->info.entered_root = mmu_current_root();
  *user_tp = ctx->tpidr_el0;
  if (ctx->info.state == EL0_CONTEXT_READY) {
    ctx->info.expected_daif = kernel->spsr & 0x3c0U;
    ctx->saved.spsr |= ctx->info.expected_daif;
  }
  kernel_return = kernel;
  ctx->info.state = EL0_CONTEXT_RUNNING;
  ctx->info.resumptions++;
  if (ctx->info.workload == EL0_WORKLOAD_APPLICATION &&
      !execution_watchdog_arm((unsigned int)(ctx - contexts),
          ctx->info.instance, ctx->info.resumptions,&ctx->info.execution))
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

bool el0_context_handle_exception(exception_frame_t *frame, uint64_t user_tp) {
  el0_slot_t *ctx = active;
  if (!ctx || ctx->info.state != EL0_CONTEXT_RUNNING || !kernel_return ||
      frame->vector != 8U || (frame->spsr & 0x1fU) != 0U)
    return false;

  if (mmu_current_root() != ctx->space->space->root_physical)
    return false;

  // SError is a system failure even with an inconsistent sync vector.
  if (((frame->esr >> 26) & 0x3fU) == 0x2fU)
    return false;
  execution_watchdog_event_t stopped={0};
  if (ctx->info.workload == EL0_WORKLOAD_APPLICATION &&
      !execution_watchdog_finish((unsigned int)(ctx-contexts),
          ctx->info.instance,ctx->info.resumptions,&stopped)) return false;

  // General ABI admission has no diagnostic PC/site policy. All ownership
  // checks precede it. Exact EC + IL + immediate; no operation runs here.
  bool syscall = frame->esr == ((0x15ULL << 26) | (1ULL << 25) |
      SYSCALL_SVC);
  if (ctx->info.workload==EL0_WORKLOAD_APPLICATION &&
      !execution_account_charge(&ctx->info.execution,&stopped,syscall)) return false;
  el0_context_trap_t action = EL0_CONTEXT_TRAP_FAULT;
#if ORGOS_DEVELOPMENT
  if (!syscall) action = el0_context_classify_svc(ctx->info.workload, frame);
#endif
  bool yield = action == EL0_CONTEXT_TRAP_YIELD;
  bool exit = action == EL0_CONTEXT_TRAP_EXIT;
  ctx->info.trapped_root = mmu_current_root();
  ctx->saved = *frame;
  ctx->tpidr_el0 = user_tp;
  if (stopped.reason==EXECUTION_FATAL) {
    if (!el0_context_capture_execution(frame,&ctx->evidence)) return false;
    ctx->detail.timeout.execution=stopped;
    ctx->info.state=EL0_CONTEXT_INTERRUPTED;
  } else if (syscall) {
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
    ctx->detail.far_valid = fault_far_valid(frame->esr);
    if (!el0_context_capture_execution(frame, &ctx->evidence))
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
  // The EL1 PC, mode, GPRs and original SP_EL0 come only from trusted
  // storage for this switch. Never retain that stack pointer after return.
  if (ctx->info.state == EL0_CONTEXT_FAULTED || ctx->info.state==EL0_CONTEXT_INTERRUPTED)
    execution_evidence_finalize(&ctx->evidence, kernel_return);
  *frame = *kernel_return;
  kernel_return = NULL;
  active = NULL;
  return true;
}

bool el0_context_handle_interrupt(exception_frame_t *frame,
    exception_frame_t *expected_continuation, uint64_t user_tp) {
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
  if ((event.reason!=EXECUTION_QUANTUM && event.reason!=EXECUTION_FATAL) ||
      !execution_account_charge(&ctx->info.execution,&event,false))
    exception_panic(frame->vector, frame->esr, frame->elr,
        frame->far, frame->spsr);
  if (event.reason==EXECUTION_FATAL &&
      !el0_context_capture_execution(frame,&ctx->evidence))
    exception_panic(frame->vector,frame->esr,frame->elr,frame->far,frame->spsr);
  ctx->saved = *frame;
  ctx->tpidr_el0 = user_tp;
  ctx->detail.timeout.execution = event;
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
  // Same full trusted continuation as synchronous return. Original IRQ
  // state is retained separately; no synchronous syndrome is fabricated.
  if (event.reason==EXECUTION_FATAL)
    execution_evidence_finalize(&ctx->evidence, kernel_return);
  *expected_continuation = *kernel_return;
  *frame = *kernel_return;
  kernel_return = NULL;
  active = NULL;
  return true;
}

bool el0_context_dispatch_quiescent(void) {
  return !creation.active && el0_context_foreground_quiescent() &&
      !user_space_borrows_active();
}
el0_dispatch_candidate_t el0_context_dispatch_candidate(unsigned int slot,
    process_ref_t *process) {
  if (!process) return EL0_DISPATCH_SKIP;
  *process = (process_ref_t){0};
  if (slot >= PROCESS_CAPACITY) return EL0_DISPATCH_SKIP;
  const el0_slot_t *ctx = &contexts[slot];
  process_ref_t p = {slot,ctx->info.instance};
  if (ctx->info.workload != EL0_WORKLOAD_APPLICATION || !el0_context_live(p) ||
      (ctx->info.state != EL0_CONTEXT_READY && ctx->info.state != EL0_CONTEXT_YIELDED))
    return EL0_DISPATCH_SKIP;
  *process = p;
  return !(ctx->saved.spsr & 0x80U) &&
      ctx->info.resumptions != UINT64_MAX &&
      user_space_process_associated(ctx->owner,p,ctx->space) ?
      EL0_DISPATCH_READY : EL0_DISPATCH_INVALID;
}

bool el0_context_resume(process_ref_t reference) {
  unsigned int id = reference.slot;
  if (!el0_context_associated(reference))
    return false;
  if (id >= EL0_CONTEXT_COUNT || creation.active || active ||
      kernel_return || servicing)
    return false;
  el0_slot_t *ctx = &contexts[id];
  if ((ctx->info.state != EL0_CONTEXT_READY &&
       ctx->info.state != EL0_CONTEXT_YIELDED) || ctx->info.kernel_failures)
    return false;
  if (ctx->info.workload == EL0_WORKLOAD_APPLICATION &&
      (!execution_watchdog_ready() || !execution_timer_irqs_enabled() ||
       (ctx->saved.spsr & 0x80U) || ctx->info.resumptions == UINT64_MAX))
    return false;
  if (!mmu_activate_process_space(reference))
    return false;
  // Probe this real owner even when it is the sole process. Enumerate
  // actual process peers only; unadmitted diagnostic borrows are separate.
  foreground_timing_token_t timing=foreground_timing_begin();
  bool valid=el0_stack_probe(ctx->space,&ctx->info.stack_mapping);
  for (unsigned int peer=0; peer<EL0_CONTEXT_COUNT; peer++) {
    if (!valid) break;
    if (peer == id || !contexts[peer].owner.generation) continue;
    valid=ownership_valid(peer) &&
        el0_stack_peer_probe(ctx->space,contexts[peer].space);
  }
  ctx->info.stack_mapping.valid=valid;
  foreground_timing_end(FOREGROUND_PROBE,timing);
  if (!valid) {
    if (!mmu_restore_kernel_space())
      exception_panic(4,0,ctx->saved.elr,0,5);
    return false;
  }
  active = ctx;
  ctx->info.kernel_failures |= el0_context_switch();
  if (ctx->info.state == EL0_CONTEXT_INTERRUPTED) {
    ctx->detail.timeout.continued_at = execution_timer_now();
    execution_watchdog_continued(&ctx->detail.timeout.execution,ctx->detail.timeout.continued_at);
  }
  if (ctx->info.workload == EL0_WORKLOAD_APPLICATION)
    execution_watchdog_leave(id, ctx->info.instance, ctx->info.resumptions);
  // Defensive restoration also covers an assembly return probe failure.
  if (!mmu_restore_kernel_space())
    exception_panic(4, 0, ctx->saved.elr, 0, 5);
  kernel_return = NULL;
  active = NULL;
  if (ctx->info.state == EL0_CONTEXT_INTERRUPTED) {
    if (ctx->detail.timeout.execution.reason==EXECUTION_FATAL) {
      ctx->info.state = EL0_CONTEXT_EXITED;
      terminate(ctx, EL0_TERMINATION_EXECUTION_TIMEOUT);
    } else ctx->info.state=EL0_CONTEXT_YIELDED;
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
    if (contexts[id].owner.generation && contexts[id].space == space)
      return true;
  return false;
}

uint64_t el0_context_storage_bytes(void) { return sizeof(contexts)+sizeof(creation); }
