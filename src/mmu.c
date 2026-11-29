#include "mmu.h"
#include "kernel_map.h"
#include "kernel_roots.h"
#include "kernel_address.h"
#include "exceptions.h"

// No normal TTBR0 kernel mappings. This zero root is selected by the very
// first high assembly instructions, before ordinary C initialization.
uint64_t kernel_idle_root[512] __attribute__((aligned(4096)));
static uint64_t upper_pages[11][512] __attribute__((aligned(4096)));
static uint64_t user_pages[2][5][512] __attribute__((aligned(4096)));
static mmu_table_ref_t upper_refs[11], user_refs[2][5], idle_ref;
static mmu_address_space_t upper, users[2], idle;
static kernel_layout_t layout;
static const physmem_map_t *ram;
static kernel_roots_t roots;
#define selected roots.active
static uint64_t pinned_sctlr;
static bool ready;
extern char __image_phys_start[], __image_phys_end[], __boot_upper_phys[];
extern char __text_start[], __text_end[], __rodata_start[], __rodata_end[];
extern char __data_start[], __data_end[], __bss_start[], __bss_end[];
extern char __stack_bottom[], __stack_top[];
extern char __el0_text_start[], __el0_text_end[];
extern char __el0_stack_bottom[], __el0_stack_top[];
extern char __el0_stack1_bottom[], __el0_stack1_top[], exception_vectors[];

static uint64_t lock(void) {
  uint64_t f;
  __asm__ volatile("mrs %0, daif\nmsr daifset, #0xf" : "=r"(f) : : "memory");
  return f;
}
static void unlock(uint64_t f) {
  __asm__ volatile("msr daif, %0" : : "r"(f) : "memory");
}
static paddr_t physical(const void *p) {
  paddr_t pa;
  if (!kernel_pointer_physical(p, 1, &pa))
    exception_panic(4, 0, (uintptr_t)physical, (uintptr_t)p, 5);
  return pa;
}
static kernel_range_t range(char *first, char *last) {
  return (kernel_range_t){physical(first), physical(last)};
}
void mmu_get_info(mmu_info_t *i) {
  if (!i) return;
  __asm__ volatile("mrs %0,id_aa64mmfr0_el1" : "=r"(i->id_aa64mmfr0));
  __asm__ volatile("mrs %0,sctlr_el1" : "=r"(i->sctlr));
  __asm__ volatile("mrs %0,tcr_el1" : "=r"(i->tcr));
  __asm__ volatile("mrs %0,mair_el1" : "=r"(i->mair));
  __asm__ volatile("mrs %0,ttbr0_el1" : "=r"(i->ttbr0));
  __asm__ volatile("mrs %0,ttbr1_el1" : "=r"(i->ttbr1));
}
bool mmu_enabled(void) { mmu_info_t i; mmu_get_info(&i); return i.sctlr & 1; }
bool mmu_granule_4k_supported(void) {
  mmu_info_t i; mmu_get_info(&i); return ((i.id_aa64mmfr0 >> 28) & 15) == 0;
}
unsigned int mmu_physical_address_bits(void) {
  static const unsigned int bits[] = {32,36,40,42,44,48,52};
  mmu_info_t i; mmu_get_info(&i);
  unsigned int n = i.id_aa64mmfr0 & 15; return n < 7 ? bits[n] : 0;
}
uint64_t mmu_ram_mapped_bytes(void) {
  return ready ? ram->described_ram_bytes : 0;
}
paddr_t mmu_current_root(void) {
  uint64_t r; __asm__ volatile("mrs %0,ttbr0_el1" : "=r"(r)); return r;
}
static bool translate(uint64_t va, bool write, bool user,
                      mmu_translation_t *r) {
  if (!r || !mmu_enabled()) return false;
  uint64_t f = lock(), par;
  if (user && write)
    __asm__ volatile("at s1e0w,%1\nisb\nmrs %0,par_el1"
        : "=r"(par) : "r"(va) : "memory");
  else if (user)
    __asm__ volatile("at s1e0r,%1\nisb\nmrs %0,par_el1"
        : "=r"(par) : "r"(va) : "memory");
  else if (write)
    __asm__ volatile("at s1e1w,%1\nisb\nmrs %0,par_el1"
        : "=r"(par) : "r"(va) : "memory");
  else
    __asm__ volatile("at s1e1r,%1\nisb\nmrs %0,par_el1"
        : "=r"(par) : "r"(va) : "memory");
  *r = (mmu_translation_t){.virtual_address = va, .par = par,
    .fault = par & 1, .fault_status = (par & 1) ? (par >> 1) & 63 : 0,
    .physical_address = (par & 1) ? 0 :
      (par & 0x000ffffffffff000ULL) | (va & 4095)};
  unlock(f); return true;
}
bool mmu_translate(uint64_t va, mmu_translation_t *r) {
  return translate(va, false, false, r);
}
bool mmu_translate_write(uint64_t va, mmu_translation_t *r) {
  return translate(va, true, false, r);
}
bool mmu_translate_user(uint64_t va, bool write, mmu_translation_t *r) {
  return translate(va, write, true, r);
}
static bool idle_valid(void) {
  for (unsigned int i = 0; i < 512; i++) if (kernel_idle_root[i]) return false;
  return idle.root_physical == physical(kernel_idle_root) &&
      idle.tables == &idle_ref && idle_ref.entries == kernel_idle_root &&
      kernel_idle_valid(&idle);
}
static bool registrations_valid(void) {
  if (upper.tables != upper_refs || upper.table_count != 11 ||
      upper.root_physical != physical(upper_pages[0])) return false;
  for (unsigned int t=0;t<11;t++)
    if (upper_refs[t].entries != upper_pages[t] ||
        upper_refs[t].physical != physical(upper_pages[t])) return false;
  for (unsigned int u=0;u<2;u++) {
    if (users[u].tables != user_refs[u] || users[u].table_count != 5 ||
        users[u].root_physical != physical(user_pages[u][0])) return false;
    for (unsigned int t=0;t<5;t++)
      if (user_refs[u][t].entries != user_pages[u][t] ||
          user_refs[u][t].physical != physical(user_pages[u][t])) return false;
  }
  return true;
}
static bool pinned(void) {
  mmu_info_t i; mmu_get_info(&i);
  uint64_t sp, pc, el, sel, vbar;
  __asm__ volatile("mov %0,sp\nadr %1,.\nmrs %2,CurrentEL\n"
      "mrs %3,SPSel\nmrs %4,vbar_el1"
      : "=r"(sp), "=r"(pc), "=r"(el), "=r"(sel), "=r"(vbar));
  mmu_translation_t t;
  if (!ready || !kernel_roots_valid(&roots) ||
      upper.state != MMU_SPACE_ACTIVE ||
      i.ttbr0 != selected->root_physical ||
      i.ttbr1 != upper.root_physical || i.tcr != MMU_TCR_DUAL_4K ||
      i.mair != MMU_MAIR_DEVICE_NC_WB || i.sctlr != pinned_sctlr ||
      vbar != (uintptr_t)exception_vectors || el != 4 || sel != 1 ||
      pc < (uintptr_t)__text_start || pc >= (uintptr_t)__text_end ||
      sp <= (uintptr_t)__stack_bottom ||
      sp > (uintptr_t)__stack_top || (sp & 15) ||
      !mmu_translate_write(sp-16, &t) || t.fault ||
      t.physical_address != physical((void *)(sp-16)) ||
      !registrations_valid() ||
      !kernel_upper_valid(&upper, ram, &layout) || !idle_valid())
    return false;
  for (unsigned int u = 0; u < 2; u++)
    if (!kernel_user_valid(&users[u], &layout, u)) return false;
  return true;
}
static void replace(uint64_t value, bool high) {
  __asm__ volatile("dsb sy" : : : "memory");
  if (high) __asm__ volatile("msr ttbr1_el1,%0" : : "r"(value) : "memory");
  else __asm__ volatile("msr ttbr0_el1,%0" : : "r"(value) : "memory");
  __asm__ volatile("isb\ntlbi vmalle1\ndsb sy\nisb" : : : "memory");
}
static void refs(mmu_table_ref_t *r, uint64_t (*pages)[512], unsigned int n,
                  bool high) {
  for (unsigned int t = 0; t < n; t++)
    r[t] = (mmu_table_ref_t){pages[t], physical(pages[t]),
      t == 0 ? 1U : high ? (t == 10 ? 3U : 2U) :
      (t == 2 || t == 4 ? 3U : 2U)};
}
bool mmu_init(const physmem_map_t *memory) {
  if (ready || !memory || !mmu_enabled() || !mmu_granule_4k_supported() ||
      mmu_physical_address_bits() < 36) return false;
  uint64_t f = lock();
  layout = (kernel_layout_t){
    .kernel = {(uintptr_t)__image_phys_start, (uintptr_t)__image_phys_end},
    .text = range(__text_start,__text_end),
    .el0_text = {(uintptr_t)__el0_text_start,(uintptr_t)__el0_text_end},
    .rodata = range(__rodata_start,__rodata_end),
    .data = range(__data_start,__data_end),
    .bss = range(__bss_start,__bss_end),
    .stack = range(__stack_bottom,__stack_top),
    .el0_stack = {range(__el0_stack_bottom,__el0_stack_top),
      range(__el0_stack1_bottom,__el0_stack1_top)}
  };
  ram = memory;
  refs(upper_refs,upper_pages,11,true);
  refs(user_refs[0],user_pages[0],5,false);
  refs(user_refs[1],user_pages[1],5,false);
  idle_ref = (mmu_table_ref_t){kernel_idle_root,physical(kernel_idle_root),1};
  // Bootstrap already selected this immutable zero root; never clear/edit it.
  idle = (mmu_address_space_t){.geometry = MMU_GEOMETRY_4K_36BIT,
    .mair = MMU_MAIR_DEVICE_NC_WB, .tcr = MMU_TCR_4K_36BIT,
    .root_physical = idle_ref.physical, .tables = &idle_ref, .table_count = 1,
    .state = MMU_SPACE_ACTIVE};
  bool ok = kernel_upper_build(&upper,upper_refs,memory,&layout) &&
      kernel_user_build(&users[0],user_refs[0],&layout,0) &&
      kernel_user_build(&users[1],user_refs[1],&layout,1);
  if (!ok || !registrations_valid() || !idle_valid() ||
      !kernel_upper_valid(&upper,ram,&layout) ||
      !kernel_user_valid(&users[0],&layout,0) ||
      !kernel_user_valid(&users[1],&layout,1) ||
      mmu_current_root() != idle.root_physical) {
    unlock(f);
    return false;
  }
  mmu_info_t before; mmu_get_info(&before);
  if (before.ttbr1 != (uintptr_t)__boot_upper_phys ||
      before.tcr != MMU_TCR_DUAL_4K || before.mair != MMU_MAIR_DEVICE_NC_WB ||
      (before.sctlr & 0x81005) != 0x81005) { unlock(f); return false; }
  pinned_sctlr = before.sctlr;
  // Both upper hierarchies map every live high instruction/data/stack page
  // to the same WB physical page. Only inactive complete tables are selected.
  replace(upper.root_physical,true);
  upper.state = MMU_SPACE_ACTIVE; idle.state = MMU_SPACE_ACTIVE;
  roots = (kernel_roots_t){.spaces = {&idle,&users[0],&users[1]},
    .active = &idle}; ready = true;
  if (!pinned()) exception_panic(4,0,(uintptr_t)mmu_init,0,5);
  unlock(f); return true;
}
const mmu_address_space_t *mmu_kernel_address_space(void) {
  return ready ? &idle : NULL;
}
const mmu_address_space_t *mmu_context_address_space(unsigned int id) {
  return ready && id < 2 ? &users[id] : NULL;
}
const mmu_address_space_t *mmu_high_address_space(void) {
  return ready ? &upper : NULL;
}
bool mmu_user_mappings_ready(void) { return mmu_kernel_valid(); }
uint64_t kernel_root_lock(void) { return lock(); }
void kernel_root_unlock(uint64_t f) { unlock(f); }
bool kernel_root_hw_valid(paddr_t expected) {
  return mmu_current_root() == expected && pinned();
}
void kernel_root_write(paddr_t pa) { replace(pa,false); }
void kernel_root_fatal(void) {
  exception_panic(4,0,(uintptr_t)kernel_root_fatal,0,5);
}
bool mmu_activate_address_space(const mmu_address_space_t *space) {
  return ready && kernel_roots_select(&roots,space);
}
bool mmu_restore_kernel_space(void) {
  return mmu_activate_address_space(&idle);
}
bool mmu_inspect(uint64_t va, mmu_descriptor_info_t *i) {
  return ready &&
      mmu_space_inspect(va >= KERNEL_BASE ? &upper : selected,va,i);
}
bool mmu_kernel_valid(void) {
  uint64_t f = lock(); bool ok = pinned(); unlock(f); return ok;
}
