#include "kernel_status.h"
#include "kernel_address.h"
#include "irq.h"
#include "gic.h"
#include "el0_layout.h"
#include "string.h"
#include "kernel_user_code.h"
#include "el0_context.h"
#include "el0_test.h"

extern char exception_vectors[], exception_sync_observed[];
extern char exception_irq_el1_observed[], exception_irq_el0_observed[];
extern char __text_start[], __text_end[], __stack_bottom[], __stack_top[];
static bool armed[2];
static uint64_t sequence;
static kernel_irq_record_t samples[2];
static kernel_observation_t sync_vector, sync_handler;
static bool sync_seen;
kernel_observation_t kernel_foreground_observation;
static bool high_code(uint64_t pc);
static bool stack(uint64_t sp);
static bool actual(uint64_t va, paddr_t *pa, bool write);

void exception_sync_entry(exception_frame_t *frame, vaddr_t pc) {
  if (pc != (uintptr_t)exception_sync_observed)
    exception_panic(frame->vector, frame->esr, frame->elr,
        frame->far, frame->spsr);
  if (frame->esr == 0x56000021ULL) {
    sync_vector = (kernel_observation_t){pc,frame->sp};
    kernel_observe(&sync_handler); sync_seen = true;
  }
  exception_dispatch(frame, 0);
}
void exception_irq_entry(exception_frame_t *frame, vaddr_t pc,
    uint64_t user_tp) {
  unsigned int path = frame->vector == 9;
  if (!armed[path]) {
    uint32_t source = irq_dispatch_observed(frame);
    if (source == GIC_IRQ_EXECUTION_TIMER) {
      exception_frame_t expected;
      if (el0_context_handle_interrupt(frame, &expected, user_tp) &&
          memcmp(frame, &expected, sizeof(*frame)))
        exception_panic(frame->vector, frame->esr, frame->elr,
            frame->far, frame->spsr);
    }
    return;
  }
  if ((frame->vector != 5 && frame->vector != 9) ||
      (frame->spsr & 0x3f) != (path ? 0U : 5U) ||
      pc != (uintptr_t)(path ? exception_irq_el0_observed :
                               exception_irq_el1_observed))
    exception_panic(frame->vector, frame->esr, frame->elr,
        frame->far, frame->spsr);
  kernel_irq_record_t *r = &samples[path];
  *r = (kernel_irq_record_t){.observed = true, .sequence = ++sequence};
  if (sequence == UINT64_MAX) armed[0] = armed[1] = false;
  r->frame = *frame; r->entry = pc;
  kernel_observation_t o; kernel_observe(&o);
  r->handler = o.pc; r->sp = o.sp;
  mmu_info_t before;mmu_get_info(&before);
  r->execution.machine=before;r->vbar=kernel_read_vbar();
  const mmu_address_space_t *upper = mmu_high_address_space();
  if (!upper || r->execution.machine.ttbr1 != upper->root_physical ||
      r->execution.machine.tcr != MMU_TCR_DUAL_4K ||
      r->execution.machine.mair != MMU_MAIR_DEVICE_NC_WB ||
      (r->execution.machine.sctlr & 0x81005) != 0x81005 ||
      r->vbar != (uintptr_t)exception_vectors ||
      !high_code(r->handler) || !stack(r->sp))
    exception_panic(frame->vector, frame->esr, frame->elr,
        frame->far, frame->spsr);
  r->handler_mapping_valid = actual(r->handler, &r->handler_pa, false);
  r->stack_mapping_valid = actual(r->sp - 16, &r->stack_pa, true);
  bool mapping_valid = r->handler_mapping_valid && r->stack_mapping_valid;
  if (path) {
    // Capture before dispatch can publish an expiry, and before owned
    // watchdog redirection can restore idle/clear the running association.
    bool owned = el0_context_capture_execution(frame, &r->execution) ||
        el0_test_capture_execution(frame, &r->execution);
    if (memcmp(&before,&r->execution.machine,sizeof(before)))
      exception_panic(frame->vector,frame->esr,frame->elr,frame->far,frame->spsr);
    mapping_valid &= owned && r->execution.captured &&
        r->execution.instruction.valid && r->execution.stack_valid &&
        r->execution.stack_mapping_valid &&
        r->execution.machine.ttbr0 == r->execution.root;
    r->interrupted_mapping_valid = r->execution.instruction.valid;
    if (r->interrupted_mapping_valid)
      r->interrupted_pa = r->execution.instruction.expected_pa;
  } else {
    execution_evidence_t *e = &r->execution;
    e->owner = EXECUTION_OWNER_KERNEL;
    e->captured = true;
    const mmu_address_space_t *idle = mmu_kernel_address_space();
    if (idle) e->root = idle->root_physical;
    e->text = (application_range_t){(uintptr_t)__text_start,
        (uintptr_t)__text_end};
    e->stack = (application_range_t){(uintptr_t)__stack_bottom,
        (uintptr_t)__stack_top};
    e->stack_valid = stack(frame->sp);
    instruction_evidence_t *i = &e->instruction;
    i->expected = high_code(frame->elr) &&
        kernel_physical_address(frame->elr, 1, &i->expected_pa);
    i->inspected = mmu_space_inspect(upper, frame->elr, &i->actual);
    if (!i->inspected) i->actual = (mmu_descriptor_info_t){0};
    const mmu_descriptor_info_t *a = &i->actual;
    i->valid = i->expected && i->inspected && a->kind == MMU_DESC_PAGE &&
        a->physical_address == i->expected_pa && a->access_permissions == 2 &&
        a->access_flag && !a->pxn && a->uxn &&
        a->attr_index == MMU_ATTR_NORMAL_WB &&
        ((a->leaf_descriptor >> 8) & 3U) == 3U;
    bool stack_expected = kernel_physical_address(e->stack.start, 1,
        &e->stack_pa);
    if (stack_expected)
      e->stack_end = e->stack_pa + e->stack.end - e->stack.start;
    e->stack_inspected = mmu_space_inspect(upper, e->stack.start,
        &e->stack_descriptor);
    if (!e->stack_inspected) e->stack_descriptor = (mmu_descriptor_info_t){0};
    a = &e->stack_descriptor;
    e->stack_mapping_valid = stack_expected && e->stack_inspected &&
        a->kind == MMU_DESC_PAGE && a->physical_address == e->stack_pa &&
        a->access_permissions == 0 && a->access_flag && a->pxn && a->uxn &&
        a->attr_index == MMU_ATTR_NORMAL_WB &&
        ((a->leaf_descriptor >> 8) & 3U) == 3U;
    r->interrupted_mapping_valid = i->valid &&
        actual(frame->elr, &r->interrupted_pa, false);
    mapping_valid &= idle && e->stack_valid && e->stack_mapping_valid &&
        r->execution.machine.ttbr0 == e->root && r->interrupted_mapping_valid;
  }
  r->count_before = irq_count();
  r->source = irq_dispatch_observed(frame);
  r->count_after = irq_count();
  mmu_info_t after; mmu_get_info(&after);
  if (memcmp(&r->frame,frame,sizeof(*frame)) ||
      memcmp(&r->execution.machine,&after,sizeof(after)) ||
      r->vbar != kernel_read_vbar())
    exception_panic(frame->vector, frame->esr, frame->elr,
        frame->far, frame->spsr);
  if (r->source != 1023U) {
    // Dispatch/EOI above must preserve EVERYTHING, even for the watchdog.
    // Only this separate owned operation may construct a continuation.
    r->redirected = r->source == GIC_IRQ_EXECUTION_TIMER &&
        el0_context_handle_interrupt(frame, &r->execution.continuation,
            user_tp);
    if (!r->redirected)
      r->execution.continuation = r->frame;
    if (memcmp(frame, &r->execution.continuation, sizeof(*frame)))
      exception_panic(frame->vector, frame->esr, frame->elr,
          frame->far, frame->spsr);
    mmu_get_info(&r->execution.returned_machine);
    mmu_info_t expected = r->execution.machine;
    if (r->redirected) {
      const mmu_address_space_t *idle = mmu_kernel_address_space();
      if (!idle || path != 1U || (frame->spsr & 0x1fU) != 5U ||
          !high_code(frame->elr) || !stack(frame->sp))
        exception_panic(frame->vector, frame->esr, frame->elr,
            frame->far, frame->spsr);
      expected.ttbr0 = idle->root_physical;
    } else if (memcmp(frame, &r->frame, sizeof(*frame))) {
      exception_panic(frame->vector, frame->esr, frame->elr,
          frame->far, frame->spsr);
    }
    if (memcmp(&expected, &r->execution.returned_machine, sizeof(expected)) ||
        r->vbar != kernel_read_vbar())
      exception_panic(frame->vector, frame->esr, frame->elr,
          frame->far, frame->spsr);
    r->execution.continuation_valid = true; // Exact comparison above.
    r->execution.finalized = true;
    r->complete = true;
    r->verified = mapping_valid && r->count_after == r->count_before + 1 &&
        (r->source == GIC_IRQ_UART0 || r->source == GIC_IRQ_PCIE_MSI ||
         r->source == GIC_IRQ_EXECUTION_TIMER);
    armed[path] = false;
  }
}
void kernel_irq_arm(void) {
  uint64_t f = kernel_irq_lock();
  memset(samples,0,sizeof(samples));
  // Exhaustion cannot silently retarget an old multipart observation.
  if (sequence != UINT64_MAX) {
    armed[0] = armed[1] = true;
  } else armed[0] = armed[1] = false;
  kernel_irq_unlock(f);
}
void kernel_irq_clear(void) {
  uint64_t f = kernel_irq_lock();
  armed[0] = armed[1] = false;
  memset(samples, 0, sizeof(samples));
  kernel_irq_unlock(f);
}
static bool high_code(uint64_t pc) {
  return !(pc & 3) && pc >= (uintptr_t)__text_start &&
      pc < (uintptr_t)__text_end;
}
static bool stack(uint64_t sp) {
  return !(sp & 15) && sp > (uintptr_t)__stack_bottom &&
      sp <= (uintptr_t)__stack_top;
}
static bool actual(uint64_t va, paddr_t *pa, bool write) {
  mmu_translation_t t;
  paddr_t expected;
  if (!kernel_physical_address(va,1,&expected) ||
      !(write ? mmu_translate_write(va,&t) : mmu_translate(va,&t)) ||
      t.fault || t.physical_address != expected) return false;
  *pa = t.physical_address; return true;
}
bool kernel_irq_read(kernel_irq_record_t records[2]) {
  if (!records) return false;
  uint64_t f = kernel_irq_lock();
  memcpy(records,samples,sizeof(samples));
  // Live MMU audits belong to execution/service admission. Their current
  // registrations may include objects that once supplied these records.
  // Historical copying must not invoke them or revisit those objects.
  kernel_irq_unlock(f);
  return true;
}

bool kernel_sync_read(kernel_observation_t *v, kernel_observation_t *h) {
  if (!v || !h) return false;
  uint64_t f = kernel_irq_lock(); *v = sync_vector; *h = sync_handler;
  paddr_t pa;
  bool seen = sync_seen && mmu_kernel_valid() && high_code(v->pc) &&
      high_code(h->pc) && stack(v->sp) && stack(h->sp) &&
      actual(v->pc,&pa,false) && actual(h->pc,&pa,false) &&
      actual(h->sp-16,&pa,true);
  kernel_irq_unlock(f); return seen;
}
