#include "kernel_runtime.h"

runtime_evidence_t kernel_runtime_evidence;
static struct {
  mmu_high_test_control_t *owner;
  runtime_manifest_t manifest;
  mmu_high_hw_state_t before;
  bool starting, active;
  uint64_t daif;
  vaddr_t pc, sp, handoff_sp;
} runtime;

_Static_assert(sizeof(kernel_services_t) == 32, "service table size");
_Static_assert(sizeof(runtime_manifest_t) == 23U * 8U,
               "runtime manifest size");
static bool high_code(const runtime_manifest_t *m, vaddr_t pc) {
  return !(pc & 3U) && pc >= m->start && pc < m->end;
}
static bool at(vaddr_t va, paddr_t pa, bool write, bool denied) {
  mmu_translation_t t;
  return mmu_high_hw_translate(va, write, &t) &&
      (denied ? t.fault && t.fault_status == 0xfU :
       !t.fault && t.physical_address == pa);
}
static bool mapped(const mmu_address_space_t *space, vaddr_t va,
    paddr_t pa, bool xn) {
  mmu_descriptor_info_t i;
  return mmu_space_inspect(space, va, &i) && i.kind == MMU_DESC_PAGE &&
      i.physical_address == pa && i.access_permissions == 2U &&
      i.pxn == xn && i.uxn && i.access_flag &&
      i.attr_index == MMU_ATTR_NORMAL_WB &&
      ((i.leaf_descriptor >> 8) & 3U) == 3U;
}
static bool mapping(mmu_high_test_control_t *c, vaddr_t high, paddr_t pa,
                      bool xn) {
  return mapped(c->kernel, pa, pa, xn) &&
      mapped(c->higher, high, pa, xn) && at(high, pa, false, false) &&
      at(high, 0, true, true);
}
static bool manifest_valid(mmu_high_test_control_t *c,
    const runtime_manifest_t *m, const kernel_services_t *services) {
  if (!m || !services || (m->start | m->end | m->code_lma) & 3U ||
      m->code_lma < c->layout.text.start ||
      m->start != MMU_TTBR1_BASE + m->code_lma ||
      m->end <= m->start || m->end - m->start > 2048U ||
      m->end > MMU_TTBR1_BASE + c->layout.text.end ||
      !high_code(m, m->entry) || m->entry != m->start ||
      m->entry_site != m->entry + 4U ||
      (m->services | m->services_lma) & 7U ||
      m->services_lma < c->layout.rodata.start ||
      m->services_lma > c->layout.rodata.end - sizeof(*services) ||
      m->services != MMU_TTBR1_BASE + m->services_lma)
    return false;
  const vaddr_t actual[] = {(uintptr_t)services->usb,
    (uintptr_t)services->midi, (uintptr_t)services->poll,
    (uintptr_t)services->delay};
  const vaddr_t expected[] = {(uintptr_t)runtime_usb,
    (uintptr_t)runtime_midi, (uintptr_t)runtime_poll,
    (uintptr_t)runtime_delay};
  for (unsigned int i = 0; i < 4; i++) {
    if (actual[i] != expected[i] || m->low_entry[i] != expected[i] ||
        !high_code(m, m->returned[i]) || !high_code(m, m->observed[i]) ||
        (m->low_entry[i] | m->low_site[i]) & 3U ||
        m->low_entry[i] < c->layout.text.start ||
        m->low_entry[i] >= c->layout.text.end ||
        m->low_site[i] < m->low_entry[i] ||
        m->low_site[i] >= c->layout.text.end ||
        !mapped(c->kernel, actual[i], actual[i], false) ||
        !at(actual[i], actual[i], false, false))
      return false;
  }
  // Complete bounded code and service-table extents, including page edges.
  for (vaddr_t va = m->start; va < m->end; va += 4U)
    if (!mapping(c, va, va - MMU_TTBR1_BASE, false)) return false;
  for (unsigned int offset = 0; offset < sizeof(*services); offset += 8U)
    if (!mapping(c, m->services + offset, m->services_lma + offset, true))
      return false;
  return true;
}
bool kernel_runtime_prepare(mmu_high_test_control_t *c,
    const runtime_manifest_t *m, const kernel_services_t *services) {
  if (!c || c->busy || runtime.starting || runtime.active) return false;
  mmu_high_hw_state_t s;
  mmu_high_hw_read(&s);
  return c->stack_phase == MMU_STACK_HIGH && c->vectors_high &&
      !c->foreground_start && !c->foreground_end &&
      s.ttbr0 == c->kernel_root && mmu_high_persistent_matches(c, &s) &&
      s.sp > MMU_TTBR1_BASE + c->layout.stack.start + 2048U &&
      at(s.sp - 16U, s.sp - 16U - MMU_TTBR1_BASE, true, false) &&
      manifest_valid(c, m, services);
}
void kernel_runtime_enter_owner(mmu_high_test_control_t *c,
    const runtime_manifest_t *m, const kernel_services_t *services) {
  uint64_t daif = mmu_high_hw_lock();
  if ((daif & 0x80U) || !kernel_runtime_prepare(c, m, services))
    mmu_high_hw_fatal("Foreground handoff precondition rejected");
  runtime.owner = c;
  runtime.manifest = *m;
  runtime.daif = daif;
  mmu_high_hw_read(&runtime.before);
  runtime.starting = true;
  c->foreground_start = m->start;
  c->foreground_end = m->end;
  kernel_runtime_jump(m->entry, &kernel_runtime_evidence, &runtime.handoff_sp);
}
void kernel_runtime_complete(vaddr_t pc, vaddr_t sp) {
  mmu_high_test_control_t *c = runtime.owner;
  mmu_high_hw_state_t now;
  mmu_high_hw_read(&now);
  const mmu_high_hw_state_t *b = &runtime.before;
  if (!c || !runtime.starting || runtime.active ||
      pc != runtime.manifest.entry_site || sp != runtime.handoff_sp ||
      !mmu_high_persistent_matches(c, &now) || now.ttbr0 != b->ttbr0 ||
      now.ttbr1 != b->ttbr1 || now.tcr != b->tcr || now.mair != b->mair ||
      now.sctlr != b->sctlr || now.vbar != b->vbar ||
      now.sp_el0 != b->sp_el0 || !mmu_el1_stack_contains(c, sp) ||
      !at(pc, pc - MMU_TTBR1_BASE, false, false) ||
      !at(sp - 16U, sp - 16U - MMU_TTBR1_BASE, true, false) ||
      mmu_high_hw_daif() != 0x3c0U)
    mmu_high_hw_fatal("Foreground high entry contract failed");
  runtime.pc = pc;
  runtime.sp = sp;
  runtime.active = true;
  runtime.starting = false;
  mmu_high_hw_unlock(runtime.daif);
  if (mmu_high_hw_daif() != runtime.daif) {
    (void)mmu_high_hw_lock();
    mmu_high_hw_fatal("Foreground entry failed to restore DAIF");
  }
}
bool kernel_runtime_report(runtime_report_t *r) {
  if (!r) return false;
  *r = (runtime_report_t){0};
  uint64_t daif = mmu_high_hw_lock();
  r->daif = daif;
  r->active = runtime.active;
  if (!runtime.active) goto done;
  mmu_high_test_control_t *c = runtime.owner;
  mmu_high_hw_read(&r->live);
  if (daif != runtime.daif || !mmu_high_persistent_matches(c, &r->live) ||
      r->live.ttbr0 != c->kernel_root ||
      !at(r->live.sp - 16U, r->live.sp - 16U - MMU_TTBR1_BASE, true, false))
    mmu_high_hw_fatal("Foreground lost its pinned kernel environment");
  r->manifest = runtime.manifest;
  r->evidence = kernel_runtime_evidence;
  r->observed_entry = runtime.pc;
  r->entry_sp = runtime.sp;
  r->verified = at(runtime.pc, runtime.pc - MMU_TTBR1_BASE, false, false);
  r->observed_pa = r->verified ? runtime.pc - MMU_TTBR1_BASE : 0;
  r->services_verified = true;
  for (unsigned int i = 0; i < 4; i++) {
    const runtime_evidence_t *e = &r->evidence;
    // A console command runs inside the current poll adapter; its previous
    // high return is still evidence, while this poll has not completed yet.
    uint64_t in_flight = e->entered[i] - e->completed[i];
    bool valid = e->completed[i] && in_flight <= (i == 2 ? 1U : 0U) &&
        e->high[i].pc == runtime.manifest.observed[i] &&
        e->low_pc[i] == runtime.manifest.low_site[i] &&
        e->caller[i] == runtime.manifest.returned[i] &&
        mmu_el1_stack_contains(c, e->high[i].sp) &&
        mmu_el1_stack_contains(c, e->low_sp[i]) &&
        e->low_sp[i] < e->high[i].sp && e->high[i].sp < runtime.sp &&
        at(e->high[i].pc, e->high[i].pc - MMU_TTBR1_BASE, false, false) &&
        at(e->high[i].sp - 16U,
           e->high[i].sp - 16U - MMU_TTBR1_BASE, true, false) &&
        at(e->low_sp[i] - 16U,
           e->low_sp[i] - 16U - MMU_TTBR1_BASE, true, false);
    r->services_verified &= valid;
  }
  r->verified &= r->services_verified;
  r->observed_foreground = r->evidence.high[1].pc;
  if (r->verified)
    r->foreground_pa = r->observed_foreground - MMU_TTBR1_BASE;
done:
  mmu_high_hw_unlock(daif);
  return r->verified;
}
