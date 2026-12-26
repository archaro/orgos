#include "kernel_status.h"
#include "kernel_address.h"
#include "irq.h"
#include "gic.h"
#include "el0_layout.h"
#include "string.h"
#include "kernel_user_code.h"
#include "el0_context.h"

extern char exception_vectors[], exception_sync_observed[];
extern char exception_irq_el1_observed[], exception_irq_el0_observed[];
extern char __text_start[], __text_end[], __stack_bottom[], __stack_top[];
static bool armed[2];
static kernel_irq_record_t samples[2];
static kernel_observation_t sync_vector, sync_handler;
static bool sync_seen;
kernel_observation_t kernel_foreground_observation;
static bool high_code(uint64_t pc);
static bool stack(uint64_t sp);

void exception_sync_entry(exception_frame_t *frame, vaddr_t pc) {
  if (pc != (uintptr_t)exception_sync_observed)
    exception_panic(frame->vector, frame->esr, frame->elr,
        frame->far, frame->spsr);
  if (frame->esr == 0x56000021ULL) {
    sync_vector = (kernel_observation_t){pc,frame->sp};
    kernel_observe(&sync_handler); sync_seen = true;
  }
  exception_dispatch(frame);
}
void exception_irq_entry(exception_frame_t *frame, vaddr_t pc) {
  unsigned int path = frame->vector == 9;
  if (!armed[path]) {
    uint32_t source = irq_dispatch_observed(frame);
    if (source == GIC_IRQ_EXECUTION_TIMER) {
      exception_frame_t expected;
      if (el0_context_handle_interrupt(frame, &expected) &&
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
  r->frame = *frame; r->entry = pc;
  kernel_observation_t o; kernel_observe(&o);
  r->handler = o.pc; r->sp = o.sp;
  mmu_get_info(&r->mmu); r->vbar = kernel_read_vbar();
  const mmu_address_space_t *upper = mmu_high_address_space();
  if (!upper || r->mmu.ttbr1 != upper->root_physical ||
      r->mmu.tcr != MMU_TCR_DUAL_4K ||
      r->mmu.mair != MMU_MAIR_DEVICE_NC_WB ||
      (r->mmu.sctlr & 0x81005) != 0x81005 ||
      r->vbar != (uintptr_t)exception_vectors ||
      !high_code(r->handler) || !stack(r->sp))
    exception_panic(frame->vector, frame->esr, frame->elr,
        frame->far, frame->spsr);
  r->count_before = irq_count();
  r->source = irq_dispatch_observed(frame);
  r->count_after = irq_count();
  mmu_info_t after; mmu_get_info(&after);
  if (memcmp(&r->frame,frame,sizeof(*frame)) ||
      memcmp(&r->mmu,&after,sizeof(after)) ||
      r->vbar != kernel_read_vbar())
    exception_panic(frame->vector, frame->esr, frame->elr,
        frame->far, frame->spsr);
  if (r->source != 1023U) {
    // Dispatch/EOI above must preserve EVERYTHING, even for the watchdog.
    // Only this separate owned operation may construct a continuation.
    r->redirected = r->source == GIC_IRQ_EXECUTION_TIMER &&
        el0_context_handle_interrupt(frame, &r->continuation);
    if (!r->redirected)
      r->continuation = r->frame;
    if (memcmp(frame, &r->continuation, sizeof(*frame)))
      exception_panic(frame->vector, frame->esr, frame->elr,
          frame->far, frame->spsr);
    mmu_get_info(&r->returned_mmu);
    mmu_info_t expected = r->mmu;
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
    if (memcmp(&expected, &r->returned_mmu, sizeof(expected)) ||
        r->vbar != kernel_read_vbar())
      exception_panic(frame->vector, frame->esr, frame->elr,
          frame->far, frame->spsr);
    r->complete = r->observed = true; armed[path] = false;
  }
}
void kernel_irq_arm(void) {
  uint64_t f = kernel_irq_lock();
  memset(samples,0,sizeof(samples)); armed[0] = armed[1] = true;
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
  bool valid = mmu_kernel_valid();
  memcpy(records,samples,sizeof(samples));
  if (!valid) {
    kernel_irq_unlock(f);
    return false;
  }
  mmu_info_t live; mmu_get_info(&live);
  for (unsigned int p = 0; p < 2; p++) {
    kernel_irq_record_t *r = &records[p];
    if (!r->observed) continue;
    r->verified = valid && r->complete && r->frame.vector == (p ? 9U : 5U) &&
        (r->frame.spsr & 0x3f) == (p ? 0U : 5U) &&
        r->count_after == r->count_before+1 &&
        (r->source == GIC_IRQ_UART0 || r->source == GIC_IRQ_PCIE_MSI ||
         r->source == GIC_IRQ_EXECUTION_TIMER) &&
        r->mmu.ttbr1 == live.ttbr1 && r->mmu.tcr == live.tcr &&
        r->vbar == (uintptr_t)exception_vectors &&
        r->mmu.mair == live.mair && r->mmu.sctlr == live.sctlr &&
        high_code(r->handler) && stack(r->sp) &&
        actual(r->handler,&r->handler_pa,false) &&
        actual(r->sp-16,&r->stack_pa,true);
    if (r->redirected)
      r->verified &= p == 1 && r->source == GIC_IRQ_EXECUTION_TIMER &&
          high_code(r->continuation.elr) && stack(r->continuation.sp) &&
          (r->continuation.spsr & 0x1fU) == 5U &&
          r->returned_mmu.ttbr0 ==
              mmu_kernel_address_space()->root_physical;
    if (p) {
      const user_space_t *s = NULL;
      for (unsigned int id = 0; id < 2; id++) {
        const user_space_t *candidate = mmu_context_user_space(id);
        if (candidate && candidate->space->root_physical == r->mmu.ttbr0)
          s = candidate;
      }
      // Static roots and immutable images outlive context reset/reuse.
      // Use the recorded root/PC, never the currently active workload.
      r->verified &= s && kernel_user_instruction_valid(s, r->frame.elr,
          &r->interrupted_pa) &&
          r->frame.sp == r->frame.sp_el0 && !(r->frame.sp & 15) &&
          r->frame.sp >= s->image->stack.start &&
          r->frame.sp <= s->image->stack.end;
    } else r->verified &= high_code(r->frame.elr) && stack(r->frame.sp) &&
        r->mmu.ttbr0 == mmu_kernel_address_space()->root_physical &&
        actual(r->frame.elr,&r->interrupted_pa,false);
  }
  kernel_irq_unlock(f); return valid;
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
