#define mmu_high_hw_translate base_translate
#include "mmu_high_fixture.h"
#undef mmu_high_hw_translate
#include "mmu_fixed.h"

static const mmu_fixed_layout_t linked = {
  .virtual = {
    .start = MMU_TTBR1_BASE + 0x86000,
    .end = MMU_TTBR1_BASE + 0x8612c,
    .entry = MMU_TTBR1_BASE + 0x860b0,
    .site = {MMU_TTBR1_BASE + 0x860d0, MMU_TTBR1_BASE + 0x86060,
      MMU_TTBR1_BASE + 0x8600c},
    .function = {{MMU_TTBR1_BASE + 0x860b0, MMU_TTBR1_BASE + 0x8612c},
      {MMU_TTBR1_BASE + 0x86040, MMU_TTBR1_BASE + 0x860b0},
      {MMU_TTBR1_BASE + 0x86000, MMU_TTBR1_BASE + 0x86040}},
    .low_return = 0x84000,
    .ro = MMU_TTBR1_BASE + 0x92000, .rw = MMU_TTBR1_BASE + 0x98000
  },
  .text_load = {0x86000, 0x87000}, .ro_load = {0x92000, 0x93000},
  .rw_load = {0x98000, 0x99000}
};
static uint64_t inputs[] = {MMU_C_GUARD_BEFORE, 6, 7};
static mmu_c_storage_t storage;
static mmu_fixed_result_t result;
static unsigned int entered, corrupt;

bool mmu_high_hw_translate(vaddr_t va, bool write, mmu_translation_t *t) {
  if (!base_translate(va, write, t)) return false;
  paddr_t pa = va >= MMU_TTBR1_BASE ? va - MMU_TTBR1_BASE : va;
  if (pa >= layout.rodata.start && pa < layout.rodata.end && write) {
    t->fault = true; t->fault_status = 0xf;
  }
  if (entered && corrupt == 8 && va == linked.virtual.site[1])
    t->physical_address ^= 4096;
  return true;
}
void mmu_c_call(uint64_t entry, mmu_c_evidence_t *e,
    const volatile uint64_t *ro, volatile mmu_c_storage_t *rw,
    mmu_c_call_t *call) {
  assert(locked && daif == 0x3c0 && control.busy);
  assert(entry == linked.virtual.entry);
  assert((uintptr_t)ro == linked.virtual.ro);
  assert((uintptr_t)rw == linked.virtual.rw);
  entered++;
  // Native backings are separate from model PAs, as in the common fixture.
  for (unsigned int i = 0; i < 3; i++) {
    e->pc[i] = linked.virtual.site[i];
    e->sp[i] = hw.sp - 160 - 48 * (i + 1);
    e->local[i] = e->sp[i] + 32;
    e->local_value[i] = i == 0 ? 6 : i == 1 ? 7 : 42;
  }
  e->caller[0] = linked.virtual.entry + 0x40;
  e->caller[1] = linked.virtual.function[1].start + 0x50;
  e->ro_address = linked.virtual.ro + 8;
  e->rw_address = linked.virtual.rw + 8;
  e->ro_value[0] = 6; e->ro_value[1] = 7;
  e->written = storage.value = 42;
  *call = (mmu_c_call_t){42, hw.sp - 160, hw.sp - 160,
    linked.virtual.low_return, 0, 0xa0000000, 0xa0000000};
  switch (corrupt) {
    case 1: e->pc[0] -= MMU_TTBR1_BASE; break;
    case 2: e->caller[0] -= MMU_TTBR1_BASE; break;
    case 3: e->ro_address -= MMU_TTBR1_BASE; break;
    case 4: e->rw_address -= MMU_TTBR1_BASE; break;
    case 5: call->low_return += MMU_TTBR1_BASE; break;
    case 6: call->result++; break;
    case 7: hw.vbar += 2048; break;
    case 9: call->failures = 1; break;
  }
}
static void setup(void) {
  reset();
  assert(mmu_high_enable(&control));
  control.vectors_high = true;
  control.vectors.vectors = 0x80800;
  hw.vbar = control.live_vbar = MMU_TTBR1_BASE + 0x80800;
  control.stack_phase = MMU_STACK_HIGH;
  hw.sp += MMU_TTBR1_BASE;
  entered = operation_count = corrupt = 0;
  storage = (mmu_c_storage_t){1, 2, 3};
}
static void reject_layout(const mmu_fixed_layout_t *bad) {
  mmu_c_manifest_t out;
  memset(&out, 0xab, sizeof(out));
  mmu_c_manifest_t old = out;
  assert(!mmu_fixed_manifest(bad, &layout, &out));
  assert(memcmp(&old, &out, sizeof(out)) == 0);
  unsigned int before_locks = locks;
  assert(!mmu_fixed_run(&control, bad, inputs, &storage, &result));
  assert(!result.layout_verified && locks == before_locks && !entered);
}
static void reject_runtime(void) {
  mmu_high_hw_state_t before = hw;
  mmu_c_storage_t data = storage;
  uint64_t masks = daif;
  assert(!mmu_fixed_run(&control, &linked, inputs, &storage, &result));
  assert(!result.execution.executed && !entered);
  assert(memcmp(&before, &hw, sizeof(hw)) == 0);
  assert(memcmp(&data, &storage, sizeof(storage)) == 0);
  assert(daif == masks && !locked && !operation_count);
}
int main(void) {
  setup();
  mmu_c_manifest_t physical;
  assert(mmu_fixed_manifest(&linked, &layout, &physical));
  assert(physical.start == linked.text_load.start &&
         physical.entry == 0x860b0);
  assert(physical.ro == linked.ro_load.start && physical.rw == 0x98000);
  assert(physical.site[2] == 0x8600c && physical.low_return == 0x84000);
  for (unsigned int mask = 0; mask < 16; mask++) {
    daif = (uint64_t)mask << 6;
    assert(mmu_fixed_run(&control, &linked, inputs, &storage, &result));
    assert(result.layout_verified && result.execution.high_entry ==
           linked.virtual.entry && result.execution.chain_verified);
    assert(result.execution.data_verified && result.execution.preserved);
    assert(result.execution.masks_restored && daif == (uint64_t)mask << 6);
  }
  setup();
  mmu_fixed_layout_t bad = linked;
  bad.text_load.start += 4096; reject_layout(&bad);
  bad = linked; bad.text_load.end++; reject_layout(&bad);
  bad = linked; bad.virtual.start -= MMU_TTBR1_BASE; reject_layout(&bad);
  bad = linked; bad.virtual.entry = 0x0080000000000000; reject_layout(&bad);
  bad = linked; bad.virtual.entry++; reject_layout(&bad);
  bad = linked; bad.virtual.ro += 8; reject_layout(&bad);
  bad = linked; bad.virtual.rw -= MMU_TTBR1_BASE; reject_layout(&bad);
  bad = linked; bad.virtual.low_return += MMU_TTBR1_BASE; reject_layout(&bad);
  bad = linked; bad.virtual.site[1] = linked.virtual.site[0];
  reject_layout(&bad);
  bad = linked; bad.virtual.function[0].end += 4; reject_layout(&bad);
  bad = linked; bad.ro_load = bad.rw_load; reject_layout(&bad);
  bad = linked; bad.rw_load = (mmu_boot_range_t){0x9a000, 0x9b000};
  reject_layout(&bad); // BSS is not fixed initialized data.
  // The original F6 API still rejects initialized-data storage.
  assert(!mmu_c_run(&control, &physical, inputs, &storage, &result.execution));
  assert(!entered);
  const unsigned int index[] = {0x86, 0x92, 0x98};
  const uint64_t bits[] = {1, 4096, 1ULL << 6, 1ULL << 7,
    1ULL << 53, 1ULL << 54, 1ULL << 10, 1ULL << 8, 1ULL << 2};
  for (unsigned int s = 0; s < 2; s++)
    for (unsigned int p = 0; p < 3; p++)
      for (unsigned int b = 0; b < sizeof(bits) / sizeof(bits[0]); b++) {
        pages[s][10][index[p]] ^= bits[b]; reject_runtime();
        pages[s][10][index[p]] ^= bits[b];
      }
  hw.ttbr1 ^= 4096; reject_runtime(); hw.ttbr1 ^= 4096;
  hw.vbar -= MMU_TTBR1_BASE; reject_runtime(); hw.vbar += MMU_TTBR1_BASE;
  hw.sp -= MMU_TTBR1_BASE; reject_runtime(); hw.sp += MMU_TTBR1_BASE;
  control.stack_phase = MMU_STACK_BOOT_LOW; reject_runtime();
  control.stack_phase = MMU_STACK_HIGH;
  control.busy = true; reject_runtime(); control.busy = false;
  for (unsigned int bad = 1; bad <= 9; bad++) {
    setup(); corrupt = bad;
    if (bad == 7) {
      fatal_expected = true;
      if (!setjmp(fatal_return)) {
        (void)mmu_fixed_run(&control, &linked, inputs, &storage, &result);
        assert(!"changed VBAR must be fatal");
      }
      assert(locked && fatal_reason);
    } else {
      assert(!mmu_fixed_run(&control, &linked, inputs, &storage, &result));
      assert(result.execution.executed && result.execution.preserved);
      assert(result.execution.masks_restored && !locked);
    }
  }
  puts("Fixed VMA/LMA manifest, execution and rejection (simulation): PASS");
  return 0;
}
