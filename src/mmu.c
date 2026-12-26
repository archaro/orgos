#include "process_limits.h"
#include "mmu.h"
#include "kernel_map.h"
#include "kernel_roots.h"
#include "kernel_address.h"
#include "exceptions.h"
#include "timer.h"
#include "foreground_timing.h"
#include "application_image.h"
#include "string.h"

// No normal TTBR0 kernel mappings. This zero root is selected by the very
// first high assembly instructions, before ordinary C initialization.
uint64_t kernel_idle_root[MMU_TABLE_ENTRIES] __attribute__((aligned(4096)));
static uint64_t upper_pages[KERNEL_UPPER_TABLE_CAPACITY][MMU_TABLE_ENTRIES]
    __attribute__((aligned(4096), section(".bss.kernel_upper_tables")));
static uint64_t user_pages[2][KERNEL_USER_TABLES][MMU_TABLE_ENTRIES]
    __attribute__((aligned(4096)));
static mmu_table_ref_t upper_refs[KERNEL_UPPER_TABLE_CAPACITY];
static mmu_table_ref_t user_refs[2][KERNEL_USER_TABLES], idle_ref;
static mmu_address_space_t upper, users[2], idle;
static kernel_layout_t layout;
static const physmem_map_t *ram;
static kernel_roots_t roots;
static uint64_t pinned_sctlr;
static bool ready;
static const char *init_error = "MMU not initialized";
const char *mmu_init_error(void) { return init_error; }
static mmu_audit_info_t audit;
extern char __image_protected_blocks[], __image_protected_end[];
extern char __boot_ram_l2_phys[], __boot_protected_l3_phys[];
extern char __image_phys_start[], __image_phys_end[], __boot_upper_phys[];
extern char __text_start[], __text_end[], __rodata_start[], __rodata_end[];
extern char __data_start[], __data_end[], __bss_start[], __bss_end[];
extern char __stack_bottom[], __stack_top[];
extern char __el0_text_start[], __el0_text_end[];
extern char __el0_stack_bottom[], __el0_stack_top[];
extern char __el0_stack1_bottom[], __el0_stack1_top[], exception_vectors[];
extern char __app_data0_start[], __app_data0_end[];
extern char __app_data1_start[], __app_data1_end[];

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
  if (!i)
    return;
  __asm__ volatile("mrs %0,id_aa64mmfr0_el1" : "=r"(i->id_aa64mmfr0));
  __asm__ volatile("mrs %0,sctlr_el1" : "=r"(i->sctlr));
  __asm__ volatile("mrs %0,tcr_el1" : "=r"(i->tcr));
  __asm__ volatile("mrs %0,mair_el1" : "=r"(i->mair));
  __asm__ volatile("mrs %0,ttbr0_el1" : "=r"(i->ttbr0));
  __asm__ volatile("mrs %0,ttbr1_el1" : "=r"(i->ttbr1));
}

bool mmu_enabled(void) {
  uint64_t sctlr;
  __asm__ volatile("mrs %0, sctlr_el1" : "=r"(sctlr));
  return (sctlr & 1U) != 0;
}

static uint64_t memory_features(void) {
  uint64_t features;
  __asm__ volatile("mrs %0, id_aa64mmfr0_el1" : "=r"(features));
  return features;
}

bool mmu_granule_4k_supported(void) {
  return ((memory_features() >> 28) & 15U) == 0;
}

unsigned int mmu_physical_address_bits(void) {
  static const unsigned int bits[] = {32, 36, 40, 42, 44, 48, 52};
  unsigned int encoding = memory_features() & 15U;
  return encoding < sizeof(bits) / sizeof(bits[0]) ? bits[encoding] : 0;
}

uint64_t mmu_ram_mapped_bytes(void) {
  return ready ? ram->described_ram_bytes : 0;
}

paddr_t mmu_current_root(void) {
  uint64_t root;
  __asm__ volatile("mrs %0, ttbr0_el1" : "=r"(root));
  return root;
}

static bool translate(uint64_t va, bool write, bool user,
                      mmu_translation_t *r) {
  if (!r || !mmu_enabled())
    return false;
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
  unlock(f);
  return true;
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
  return idle.root_physical == physical(kernel_idle_root) &&
      idle.tables == &idle_ref && idle_ref.entries == kernel_idle_root &&
      kernel_idle_valid(&idle);
}

static bool registrations_valid(void) {
  if (upper.tables != upper_refs ||
      upper.table_count != kernel_upper_table_count(ram, layout.kernel.end) ||
      upper.root_physical != physical(upper_pages[0]))
    return false;
  for (unsigned int t = 0; t < upper.table_count; t++) {
    if (upper_refs[t].entries != upper_pages[t] ||
        upper_refs[t].physical != physical(upper_pages[t]))
      return false;
  }
  for (unsigned int u = 0; u < 2; u++) {
    if (users[u].tables != user_refs[u] ||
        users[u].table_count != KERNEL_USER_TABLES ||
        users[u].root_physical != physical(user_pages[u][0]))
      return false;
    for (unsigned int t = 0; t < KERNEL_USER_TABLES; t++) {
      if (user_refs[u][t].entries != user_pages[u][t] ||
          user_refs[u][t].physical != physical(user_pages[u][t]))
        return false;
    }
  }
  return true;
}

static bool pinned_live(void) {
  mmu_info_t i;
  mmu_get_info(&i);
  uint64_t sp, pc, el, sel, vbar;
  __asm__ volatile("mov %0,sp\nadr %1,.\nmrs %2,CurrentEL\n"
      "mrs %3,SPSel\nmrs %4,vbar_el1"
      : "=r"(sp), "=r"(pc), "=r"(el), "=r"(sel), "=r"(vbar));
  mmu_translation_t t;
  if (!ready || !kernel_roots_valid(&roots) ||
      upper.state != MMU_SPACE_ACTIVE ||
      i.ttbr0 != roots.active->root_physical ||
      i.ttbr1 != upper.root_physical || i.tcr != MMU_TCR_DUAL_4K ||
      i.mair != MMU_MAIR_DEVICE_NC_WB || i.sctlr != pinned_sctlr ||
      vbar != (uintptr_t)exception_vectors || el != 4 || sel != 1 ||
      pc < (uintptr_t)__text_start || pc >= (uintptr_t)__text_end ||
      sp <= (uintptr_t)__stack_bottom ||
      sp > (uintptr_t)__stack_top || (sp & 15) ||
      !mmu_translate_write(sp-16, &t) || t.fault ||
      t.physical_address != physical((void *)(sp-16)) ||
      !registrations_valid())
    return false;
  return true;
}

static bool pinned_check(void) {
  if (!pinned_live() || !kernel_upper_valid(&upper, ram, &layout) ||
      !idle_valid())
    return false;
  for (unsigned int u = 0; u < 2; u++)
    if (!kernel_user_valid(&users[u], &layout, u))
      return false;
  return true;
}

static bool pinned(void) {
  foreground_timing_token_t sample = foreground_timing_begin();
  bool valid = pinned_check();
  foreground_timing_end(FOREGROUND_MMU, sample);
  return valid;
}

static void replace(uint64_t value, bool high) {
  __asm__ volatile("dsb sy" : : : "memory");
  if (high)
    __asm__ volatile("msr ttbr1_el1,%0" : : "r"(value) : "memory");
  else
    __asm__ volatile("msr ttbr0_el1,%0" : : "r"(value) : "memory");
  __asm__ volatile("isb\ntlbi vmalle1\ndsb sy\nisb" : : : "memory");
}
// Registration order is part of kernel_map.c's fixed hierarchy contract:
// upper = L1, eight RAM L2s, PCIe L2, protected then RAM-boundary L3;
// user = L1, code L2/L3, stack L2/L3. Keep levels explicit rather than
// encoding both different hierarchies in a nested conditional.
static void register_tables(mmu_table_ref_t *refs,
    uint64_t (*pages)[MMU_TABLE_ENTRIES], const unsigned int *levels,
    unsigned int count) {
  for (unsigned int t = 0; t < count; t++) {
    refs[t] = (mmu_table_ref_t){
      .entries = pages[t], .physical = physical(pages[t]), .level = levels[t]
    };
  }
}

static bool bootstrap_capacity_valid(unsigned int blocks) {
  paddr_t first = (uintptr_t)__boot_protected_l3_phys;
  const uint64_t *l2 = kernel_ram_pointer((uintptr_t)__boot_ram_l2_phys,
      KERNEL_IMAGE_L3_CAPACITY * sizeof(uint64_t));
  if (!l2)
    return false;
  for (unsigned int i = 0; i < KERNEL_IMAGE_L3_CAPACITY; i++) {
    uint64_t expected = i < blocks ? (first + i * MMU_PAGE_SIZE) | 3U :
        (i * MMU_BLOCK_SIZE) | UINT64_C(0x0060000000000709);
    if (l2[i] != expected)
      return false;
  }
  if (blocks < KERNEL_IMAGE_L3_CAPACITY) {
    size_t bytes = (KERNEL_IMAGE_L3_CAPACITY - blocks) * MMU_PAGE_SIZE;
    const uint64_t *tail = kernel_ram_pointer(first + blocks * MMU_PAGE_SIZE,
        bytes);
    if (!tail)
      return false;
    for (size_t i = 0; i < bytes / sizeof(*tail); i++)
      if (tail[i])
        return false;
  }
  return true;
}

static bool register_owned_tables(void) {
  unsigned int blocks = kernel_image_blocks(layout.kernel.end);
  unsigned int count = kernel_upper_table_count(ram, layout.kernel.end);
  if (!count || count > KERNEL_UPPER_TABLE_CAPACITY) {
    init_error = "MMU RAM L3 table capacity";
    return false;
  }
  if (!blocks || blocks != (uintptr_t)__image_protected_blocks ||
      blocks * MMU_BLOCK_SIZE != (uintptr_t)__image_protected_end ||
      !bootstrap_capacity_valid(blocks))
    return false;
  // All reserved storage was cleared by physical bootstrap BSS clearing.
  // Inspect inactive pages once; only active refs participate in audits.
  for (unsigned int t = count; t < KERNEL_UPPER_TABLE_CAPACITY; t++)
    for (unsigned int i = 0; i < MMU_TABLE_ENTRIES; i++)
      if (upper_pages[t][i])
        return false;
  for (unsigned int t = 0; t < count; t++)
    upper_refs[t] = (mmu_table_ref_t){.entries = upper_pages[t],
        .physical = physical(upper_pages[t]),
        .level = t == 0 ? 1U : t < KERNEL_UPPER_BASE_TABLES ? 2U : 3U};
  static const unsigned int user_levels[KERNEL_USER_TABLES] = {1, 2, 3, 2, 3};
  for (unsigned int u = 0; u < 2; u++)
    register_tables(user_refs[u], user_pages[u], user_levels,
                    KERNEL_USER_TABLES);
  idle_ref = (mmu_table_ref_t){
    .entries = kernel_idle_root, .physical = physical(kernel_idle_root),
    .level = 1
  };
  return true;
}

bool mmu_init(const physmem_map_t *memory) {
  init_error = "MMU prerequisites or application image";
  if (ready || !memory || !mmu_enabled() || !mmu_granule_4k_supported() ||
      mmu_physical_address_bits() < 36 || !application_image_valid())
    return false;
  if (!kernel_ram_valid(memory)) {
    init_error = "MMU invalid RAM geometry";
    return false;
  }
  uint64_t f = lock();
  layout = (kernel_layout_t){
    .kernel = {(uintptr_t)__image_phys_start, (uintptr_t)__image_phys_end},
    .text = range(__text_start, __text_end),
    .el0_text = {(uintptr_t)__el0_text_start,(uintptr_t)__el0_text_end},
    .rodata = range(__rodata_start, __rodata_end),
    .data = range(__data_start, __data_end),
    .bss = range(__bss_start, __bss_end),
    .stack = range(__stack_bottom, __stack_top),
    .el0_stack = {range(__el0_stack_bottom, __el0_stack_top),
      range(__el0_stack1_bottom, __el0_stack1_top)},
    .app_payload = {physical(__app_payload_start),
                    physical(__app_payload_end)},
    .app_text = {physical(application_image.text.backing),
      physical(application_image.text.backing) +
      application_image.text.mapping_end - application_image.text.start},
    .app_constants = {physical(application_image.constants.backing),
      physical(application_image.constants.backing) +
      application_image.constants.mapping_end -
      application_image.constants.start},
    .app_data = {range(__app_data0_start, __app_data0_end),
                 range(__app_data1_start, __app_data1_end)}
  };
  // NOLOAD backing is not firmware-initialized. Clear before sealing any
  // root that could expose it; no EL0 context can be live during mmu_init.
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++)
    memset(application_data_backing(id), 0,
           EL0_APP_DATA_BYTES);
  ram = memory;
  init_error = "MMU bootstrap or table backing registration";
  if (!register_owned_tables()) {
    unlock(f);
    return false;
  }
  // Bootstrap already selected this immutable zero root; never clear/edit it.
  idle = (mmu_address_space_t){.geometry = MMU_GEOMETRY_4K_36BIT,
    .mair = MMU_MAIR_DEVICE_NC_WB, .tcr = MMU_TCR_4K_36BIT,
    .root_physical = idle_ref.physical, .tables = &idle_ref, .table_count = 1,
    .state = MMU_SPACE_ACTIVE};
  init_error = "MMU mapping construction or kernel RAM coverage";
  bool ok = kernel_upper_build(&upper, upper_refs,
      kernel_upper_table_count(memory, layout.kernel.end), memory, &layout) &&
      kernel_user_build(&users[0],user_refs[0], &layout, 0) &&
      kernel_user_build(&users[1],user_refs[1], &layout, 1);
  if (!ok) {
    unlock(f);
    return false;
  }
  init_error = "MMU structural mapping validation";
  if (!registrations_valid() || !idle_valid() ||
      !kernel_upper_valid(&upper, ram, &layout) ||
      !kernel_user_valid(&users[0], &layout, 0) ||
      !kernel_user_valid(&users[1], &layout, 1) ||
      mmu_current_root() != idle.root_physical) {
    unlock(f);
    return false;
  }
  init_error = "MMU bootstrap register state";
  mmu_info_t before;
  mmu_get_info(&before);
  if (before.ttbr1 != (uintptr_t)__boot_upper_phys ||
      before.tcr != MMU_TCR_DUAL_4K || before.mair != MMU_MAIR_DEVICE_NC_WB ||
      (before.sctlr & 0x81005) != 0x81005) {
    unlock(f);
    return false;
  }
  pinned_sctlr = before.sctlr;
  // Both upper hierarchies map every live high instruction/data/stack page
  // to the same WB physical page. Only inactive complete tables are selected.
  replace(upper.root_physical, true);
  upper.state = MMU_SPACE_ACTIVE;
  idle.state = MMU_SPACE_ACTIVE;
  roots = (kernel_roots_t){
    .spaces = {&idle, &users[0], &users[1]}, .active = &idle
  };
  ready = true;
  if (!pinned())
    exception_panic(4, 0, (uintptr_t)mmu_init, 0, 5);
  init_error = "MMU initialized";
  unlock(f);
  return true;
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

bool mmu_user_mappings_ready(void) {
  return mmu_kernel_valid();
}

bool mmu_user_mappings_live(void) {
  uint64_t flags = lock();
  bool valid = pinned_live();
  unlock(flags);
  return valid;
}

uint64_t kernel_root_lock(void) {
  return lock();
}

void kernel_root_unlock(uint64_t flags) {
  unlock(flags);
}

bool kernel_root_hw_valid(paddr_t expected) {
  return mmu_current_root() == expected && pinned();
}

void kernel_root_write(paddr_t pa) {
  replace(pa, false);
}

void kernel_root_fatal(void) {
  exception_panic(4, 0, (uintptr_t)kernel_root_fatal, 0, 5);
}

bool mmu_activate_address_space(const mmu_address_space_t *space) {
  return ready && kernel_roots_select(&roots, space);
}

bool mmu_restore_kernel_space(void) {
  return mmu_activate_address_space(&idle);
}

bool mmu_inspect(uint64_t va, mmu_descriptor_info_t *i) {
  return ready &&
      mmu_space_inspect(va >= KERNEL_BASE ? &upper : roots.active, va, i);
}

bool mmu_kernel_valid(void) {
  uint64_t flags = lock();
  // Opt-in timing keeps MMIO counter reads off the ordinary path. Measure
  // the audit while masked; this does not include lock/unlock overhead.
  bool measure = ready && audit.active;
  uint64_t started = measure ? timer_now_us() : 0;
  bool valid = pinned();
  if (measure) {
    uint64_t elapsed = timer_now_us() - started;
    audit.calls++;
    audit.failures += !valid;
    audit.total_us += elapsed;
    if (elapsed > audit.max_us)
      audit.max_us = elapsed;
  }
  unlock(flags);
  return valid;
}

void mmu_audit_start(void) {
  uint64_t flags = lock();
  audit = (mmu_audit_info_t){.active = true};
  unlock(flags);
}

void mmu_audit_stop(void) {
  uint64_t flags = lock();
  audit.active = false;
  unlock(flags);
}

void mmu_audit_read(mmu_audit_info_t *info) {
  if (!info)
    return;
  uint64_t flags = lock();
  *info = audit;
  unlock(flags);
}
