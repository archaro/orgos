#define mmu_high_hw_translate base_translate
#include "mmu_high_fixture.h"
#undef mmu_high_hw_translate
#include "kernel_runtime.h"
#include <unistd.h>
#include <sys/wait.h>

__asm__(".global runtime_usb\n.set runtime_usb, 0x84000\n"
        ".global runtime_midi\n.set runtime_midi, 0x84100\n"
        ".global runtime_poll\n.set runtime_poll, 0x84200\n"
        ".global runtime_delay\n.set runtime_delay, 0x84300\n");
extern runtime_evidence_t kernel_runtime_evidence;
static runtime_manifest_t manifest = {
  .start = MMU_TTBR1_BASE + 0x86000, .end = MMU_TTBR1_BASE + 0x86100,
  .entry = MMU_TTBR1_BASE + 0x86000, .entry_site = MMU_TTBR1_BASE + 0x86004,
  .services = MMU_TTBR1_BASE + 0x92000,
  .code_lma = 0x86000, .services_lma = 0x92000,
  .returned = {MMU_TTBR1_BASE+0x86040, MMU_TTBR1_BASE+0x86050,
    MMU_TTBR1_BASE+0x86060, MMU_TTBR1_BASE+0x86070},
  .observed = {MMU_TTBR1_BASE+0x86040, MMU_TTBR1_BASE+0x86054,
    MMU_TTBR1_BASE+0x86068, MMU_TTBR1_BASE+0x86070},
  .low_entry = {0x84000, 0x84100, 0x84200, 0x84300},
  .low_site = {0x8400c, 0x8410c, 0x8420c, 0x8430c}
};
static kernel_services_t services;
static jmp_buf entered;
static unsigned int jumps;
bool mmu_high_hw_translate(vaddr_t va, bool write, mmu_translation_t *t) {
  if (!base_translate(va, write, t)) return false;
  paddr_t pa = va >= MMU_TTBR1_BASE ? va-MMU_TTBR1_BASE : va;
  if (write && pa >= layout.rodata.start && pa < layout.rodata.end) {
    t->fault = true; t->fault_status = 0xf;
  }
  return true;
}
__attribute__((noreturn)) void kernel_runtime_jump(vaddr_t entry,
    runtime_evidence_t *e, vaddr_t *handoff_sp) {
  assert(locked && daif == 0x3c0 && entry == manifest.entry);
  assert(e == &kernel_runtime_evidence);
  assert(control.foreground_start == manifest.start);
  *handoff_sp = hw.sp;
  jumps++;
  longjmp(entered, 1); // Simulation only: no native SP/PC transition.
}
static void setup(void) {
  reset();
  assert(mmu_high_enable(&control));
  control.vectors_high = true; control.vectors.vectors = 0x80800;
  hw.vbar = control.live_vbar = MMU_TTBR1_BASE + 0x80800;
  control.stack_phase = MMU_STACK_HIGH; hw.sp += MMU_TTBR1_BASE;
  services = (kernel_services_t){runtime_usb, runtime_midi,
    runtime_poll, runtime_delay};
  operation_count = 0;
}
static void reject(void) {
  mmu_high_hw_state_t before = hw;
  uint64_t flags = mmu_high_hw_lock();
  assert(!kernel_runtime_prepare(&control, &manifest, &services));
  mmu_high_hw_unlock(flags);
  assert(!memcmp(&before, &hw, sizeof(hw)) && !jumps && !operation_count);
  assert(!control.foreground_start && !control.foreground_end);
}
static void transfer(void) {
  if (!setjmp(entered))
    kernel_runtime_enter_owner(&control, &manifest, &services);
}
int main(void) {
  setup();
  manifest.entry++; reject(); manifest.entry--;
  manifest.entry += 4; reject(); manifest.entry -= 4;
  manifest.code_lma += 4096; reject(); manifest.code_lma -= 4096;
  manifest.services_lma++; reject(); manifest.services_lma--;
  manifest.returned[0] -= MMU_TTBR1_BASE; reject();
  manifest.returned[0] += MMU_TTBR1_BASE;
  services.usb = runtime_midi; reject(); services.usb = runtime_usb;
  services.poll = NULL; reject(); services.poll = runtime_poll;
  hw.ttbr1 ^= 4096; reject(); hw.ttbr1 ^= 4096;
  hw.vbar -= MMU_TTBR1_BASE; reject(); hw.vbar += MMU_TTBR1_BASE;
  hw.sp -= MMU_TTBR1_BASE; reject(); hw.sp += MMU_TTBR1_BASE;
  control.stack_phase = MMU_STACK_BOOT_LOW; reject();
  control.stack_phase = MMU_STACK_HIGH;
  const unsigned int pages_to_test[] = {0x86, 0x92};
  const uint64_t bits[] = {1, 4096, 1ULL<<6, 1ULL<<7, 1ULL<<53,
    1ULL<<54, 1ULL<<10, 1ULL<<8, 1ULL<<2};
  for (unsigned int p = 0; p < 2; p++)
    for (unsigned int b = 0; b < sizeof(bits)/sizeof(bits[0]); b++) {
      pages[1][10][pages_to_test[p]] ^= bits[b]; reject();
      pages[1][10][pages_to_test[p]] ^= bits[b];
    }
  assert(!mmu_kernel_pc_valid(&control, manifest.entry));
  // Failed permanent transfers are disposable boots, never recoveries.
  for (unsigned int bad = 1; bad <= 5; bad++) {
    pid_t child = fork(); assert(child >= 0);
    if (!child) {
      transfer(); fatal_expected = true;
      volatile vaddr_t pc = manifest.entry_site, sp = hw.sp;
      if (bad == 1) pc -= MMU_TTBR1_BASE;
      if (bad == 2) sp -= 16;
      if (bad == 3) hw.ttbr1 ^= 4096;
      if (bad == 4) hw.vbar -= MMU_TTBR1_BASE;
      if (bad == 5) bad_unlock = true;
      if (!setjmp(fatal_return)) {
        kernel_runtime_complete(pc, sp); _exit(1);
      }
      assert(locked); _exit(0);
    }
    int status; assert(waitpid(child, &status, 0) == child);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
  }
  transfer();
  kernel_runtime_complete(manifest.entry_site, hw.sp);
  assert(!locked && daif == 0x340 && jumps == 1);
  assert(mmu_kernel_pc_valid(&control, manifest.entry));
  assert(!mmu_kernel_pc_valid(&control, manifest.end));
  assert(!mmu_kernel_pc_valid(&control, MMU_TTBR1_BASE+0x88000));
  uint64_t flags = mmu_high_hw_lock();
  assert(!kernel_runtime_prepare(&control, &manifest, &services));
  mmu_high_hw_unlock(flags);
  for (unsigned int i = 0; i < 4; i++) {
    kernel_runtime_evidence.high[i] = (runtime_observation_t){
      manifest.observed[i], hw.sp-64};
    kernel_runtime_evidence.low_sp[i] = hw.sp-96;
    kernel_runtime_evidence.low_pc[i] = manifest.low_site[i];
    kernel_runtime_evidence.caller[i] = manifest.returned[i];
    kernel_runtime_evidence.entered[i] = 4;
    kernel_runtime_evidence.completed[i] = 4;
  }
  // Report during the active console poll.
  kernel_runtime_evidence.entered[2]++;
  runtime_report_t report;
  assert(kernel_runtime_report(&report) && report.active && report.verified);
  assert(report.observed_entry == manifest.entry_site);
  assert(report.observed_pa == manifest.entry_site-MMU_TTBR1_BASE);
  kernel_runtime_evidence.caller[0] -= MMU_TTBR1_BASE;
  assert(!kernel_runtime_report(&report) && !report.services_verified);
  kernel_runtime_evidence.caller[0] += MMU_TTBR1_BASE;
  kernel_runtime_evidence.high[1].pc -= MMU_TTBR1_BASE;
  assert(!kernel_runtime_report(&report));
  kernel_runtime_evidence.high[1].pc += MMU_TTBR1_BASE;
  hw.ttbr1 ^= 4096; fatal_expected = true;
  if (!setjmp(fatal_return)) {
    (void)kernel_runtime_report(&report); assert(!"corrupt regime returned");
  }
  assert(locked);
  puts("Foreground handoff, service evidence "
       "and strict PC admission (simulation): PASS");
  return 0;
}
