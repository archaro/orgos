#include "process_reference_test.h"
#include "process_limits.h"
// Focused host check of actual mapping, admission and controlled-copy code.
// Only hardware/root and trusted address conversion boundaries are modeled.
// The temporary linked fixture supplies a real multi-page data template.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/application_image.h"
#include "../src/el0_context.h"
#include "../src/kernel_address.h"
#include "../src/kernel_map.h"
#include "../src/kernel_user_code.h"
#include "../src/development_config.h"
#include "../src/user_memory.h"
#include "../src/midi_resources.h"
#include "../src/midi_output.h"

extern const void *native_user_table_storage(unsigned int slot);
extern unsigned char __el0_stack_bottom[], __el0_stack1_bottom[];
static unsigned char *stacks[EL0_CONTEXT_COUNT] = {
  __el0_stack_bottom, __el0_stack1_bottom};
static uint64_t (*tables[EL0_CONTEXT_COUNT])[MMU_TABLE_ENTRIES];
static mmu_table_ref_t *refs[EL0_CONTEXT_COUNT];
static mmu_address_space_t *users[EL0_CONTEXT_COUNT];
static mmu_address_space_t idle = {.root_physical = 0x210000};
static paddr_t current_root = 0x210000;
static kernel_layout_t layout;
static unsigned char observed[EL0_APP_DATA_BYTES];
static unsigned char saved[EL0_CONTEXT_COUNT][EL0_APP_DATA_BYTES];
static unsigned char saved_stacks[EL0_CONTEXT_COUNT][EL0_STACK_BYTES];

static bool address(const void *p, size_t n, const void *base,
    size_t bytes, paddr_t physical, paddr_t *result) {
  uintptr_t a = (uintptr_t)p, b = (uintptr_t)base;
  if (!n || a < b || a - b >= bytes || n > bytes - (a - b))
    return false;
  *result = physical + a - b;
  return true;
}

bool kernel_pointer_physical(const void *p, size_t n, paddr_t *result) {
#ifdef RUNTIME_FACTORY_TEST
  extern bool native_factory_pointer(const void *, size_t, paddr_t *);
  if (native_factory_pointer(p, n, result)) return true;
#endif
  extern unsigned char __app_data0_start[], __app_data1_start[];
  return address(p, n, __app_payload_start, application_image.payload_size,
             0x100000, result) ||
      address(p, n, native_user_table_storage(0),
          EL0_CONTEXT_COUNT * KERNEL_USER_TABLES * MMU_PAGE_SIZE,
          0x200000, result) ||
      address(p, n, __el0_stack_bottom, EL0_STACK_BYTES, 0x2fc000, result) ||
      address(p, n, __el0_stack1_bottom, EL0_STACK_BYTES, 0x2fd000, result) ||
      address(p, n, __app_data0_start, EL0_APP_DATA_BYTES, 0x2fe000, result) ||
      address(p, n, __app_data1_start, EL0_APP_DATA_BYTES,
             0x2fe000 + EL0_APP_DATA_BYTES, result);
}

bool mmu_enabled(void) { return true; }
#ifndef INSTANCE_LIFETIME_TEST
bool el0_test_active(void) { return false; }
#endif
paddr_t mmu_current_root(void) { return current_root; }
bool native_forbid_live_audit;
bool mmu_kernel_valid(void) {
  assert(!native_forbid_live_audit);
#ifdef RUNTIME_FACTORY_TEST
  extern bool native_registry_valid(void);
  return native_registry_valid();
#else
  return current_root == idle.root_physical;
#endif
}
#ifdef INSTANCE_LIFETIME_TEST
#ifndef RUNTIME_FACTORY_TEST
bool mmu_activate_address_space(const mmu_address_space_t *space) {
  current_root = space->root_physical;
  return true;
}
bool mmu_restore_kernel_space(void) {
  current_root = idle.root_physical;
  return true;
}
#endif
extern void instance_lifetime_test(void);
#else
bool uart_rx_discard_pending(void) { return true; }
uint64_t timer_now_us(void) { return 0; }
midi_status_t midi_port_close(midi_port_handle_t *h) {
  (void)h; return MIDI_STATUS_NOT_OPEN;
}
bool midi_output_get_info(uint32_t g, midi_output_info_t *i) {
  (void)g; (void)i; return false;
}
midi_status_t midi_port_sysex_get_info(const midi_port_sysex_t *s,
    midi_port_sysex_info_t *i) {
  (void)s;(void)i;assert(!"unexpected session in resource-only fixture");
  return MIDI_STATUS_FAILED;
}
midi_status_t midi_port_sysex_cancel(midi_port_sysex_t *s) {
  (void)s;assert(!"unexpected session in resource-only fixture");return MIDI_STATUS_FAILED;
}
midi_status_t midi_port_sysex_end(midi_port_sysex_t *s) {
  (void)s;assert(!"unexpected session in resource-only fixture");return MIDI_STATUS_FAILED;
}


// These tests reject entry before any architecture transition.
#ifndef RUNTIME_FACTORY_TEST
bool mmu_activate_address_space(const mmu_address_space_t *space) {
  (void)space; abort();
}
bool mmu_restore_kernel_space(void) { abort(); }
#endif
uint64_t el0_context_switch(void) { abort(); }
void exception_panic(uint64_t vector, uint64_t esr, uint64_t pc,
    uint64_t far, uint64_t spsr) {
  (void)vector; (void)esr; (void)pc; (void)far; (void)spsr; abort();
}
// Capacity-only checks never enter EL0, but admission shares start code.
bool execution_timer_irqs_enabled(void) { return false; }
uint64_t execution_timer_now(void) { return 0; }
uint64_t execution_timer_control(void) { return 0; }
void execution_timer_stop(void) {}
void execution_timer_start(uint64_t deadline) { (void)deadline; }
uint64_t kernel_irq_lock(void) { return 0; }
void kernel_irq_unlock(uint64_t flags) { (void)flags; }
#endif
const mmu_address_space_t *mmu_kernel_address_space(void) { return &idle; }
bool mmu_user_mappings_ready(void) {
  return kernel_user_valid(user_space_static(0)) &&
      kernel_user_valid(user_space_static(1));
}
bool mmu_user_mappings_live(void) { return mmu_user_mappings_ready(); }
const user_space_t *mmu_context_user_space(unsigned int id) {
  return user_space_static(id);
}
bool mmu_inspect(uint64_t va, mmu_descriptor_info_t *result) {
#ifdef RUNTIME_FACTORY_TEST
  extern const mmu_address_space_t *native_selected_space(void);
  return mmu_space_inspect(native_selected_space(),va,result);
#else
  for (unsigned int i=0; i<EL0_CONTEXT_COUNT; i++)
    if (users[i]->root_physical == current_root)
      return mmu_space_inspect(users[i], va, result);
  return false;
#endif
}
void mmu_get_info(mmu_info_t *info) {
  *info=(mmu_info_t){.ttbr0=mmu_current_root(),.tcr=MMU_TCR_DUAL_4K,
      .mair=MMU_MAIR_DEVICE_NC_WB,.sctlr=0x81005,.ttbr1=0x220000};
}
bool mmu_translate_user(uint64_t va, bool write, mmu_translation_t *result) {
  mmu_descriptor_info_t info;
#ifdef RUNTIME_FACTORY_TEST
  if (va >= KERNEL_BASE) {
    *result=(mmu_translation_t){.virtual_address=va,.fault=true,
      .fault_status=0xf};return true;
  }
#endif
  if (!mmu_inspect(va, &info)) return false;
  bool fault=info.kind == MMU_DESC_UNMAPPED ||
      (write && info.access_permissions != 1U);
  *result=(mmu_translation_t){.virtual_address=va, .fault=fault,
      .physical_address=fault ? 0 : info.physical_address,
      .fault_status=fault ? (info.kind == MMU_DESC_UNMAPPED ?
          4U + info.level : 12U + info.level) : 0};
  return true;
}

static void mapped(unsigned int id, vaddr_t va, paddr_t pa, bool write,
    bool execute) {
  mmu_descriptor_info_t info;
  assert(mmu_space_inspect(users[id], va, &info));
  assert(info.kind == MMU_DESC_PAGE && info.physical_address == pa);
  assert(info.access_permissions == (write ? 1U : 3U));
  assert(info.pxn && info.uxn == !execute && info.access_flag);
  assert(info.attr_index == MMU_ATTR_NORMAL_WB);
}

static void absent(unsigned int id, vaddr_t va) {
  mmu_descriptor_info_t info;
  assert(mmu_space_inspect(users[id], va, &info));
  assert(info.kind == MMU_DESC_UNMAPPED);
}

static void mappings(void) {
  const application_image_t *a = &application_image;
  layout = (kernel_layout_t){
    .kernel = {0x80000, 0x307000},
    .text = {0x81000, 0x90000}, .el0_text = {0x90000, 0x91000},
    .rodata = {0x91000, 0x140000}, .data = {0x140000, 0x141000},
    .bss = {0x141000, 0x2f8000}, .stack = {0x2f8000, 0x2fc000},
    .static_stacks = {{0x2fc000, 0x2fd000}, {0x2fd000, 0x2fe000}},
    .app_payload = {0x100000, 0x100000 + a->payload_size},
    .static_data = {{0x2fe000, 0x2fe000 + EL0_APP_DATA_BYTES},
      {0x2fe000 + EL0_APP_DATA_BYTES, 0x2fe000 + 2 * EL0_APP_DATA_BYTES}}
  };
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    tables[id]=(uint64_t (*)[MMU_TABLE_ENTRIES])native_user_table_storage(id);
    refs[id]=(mmu_table_ref_t *)user_space_static(id)->tables;
    users[id]=(mmu_address_space_t *)user_space_static(id)->space;
  }
  assert(layout.kernel.end > layout.static_data[1].end);
  assert(user_space_static_init(&layout));
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    assert(kernel_user_build(user_space_static(id)));
    assert(kernel_user_valid(user_space_static(id)));
    for (unsigned int page = 0; page < EL0_APP_DATA_PAGES; page++) {
      uint64_t offset = page * EL0_APP_PAGE_SIZE;
      mapped(id, EL0_APP_DATA_VA + offset,
          mmu_context_user_space(id)->writable.physical.start + offset, true,
              false);
      mapped(id, EL0_APP_DATA_VA + offset + EL0_APP_PAGE_SIZE - 1,
          mmu_context_user_space(id)->writable.physical.start + offset +
              EL0_APP_PAGE_SIZE - 1,
          true, false);
      absent(id, mmu_context_user_space(id)->writable.physical.start + offset);
      absent(id, mmu_context_user_space(1U - id)->writable.physical.start +
          offset);
      unsigned int leaf = (EL0_APP_DATA_VA / EL0_APP_PAGE_SIZE + page) % 512;
      uint64_t original = tables[id][4][leaf];
      const uint64_t corrupt[] = {0, original ^ (1ULL << 54),
        original ^ (1ULL << 6), original + EL0_APP_PAGE_SIZE};
      for (unsigned int n = 0; n < sizeof(corrupt) / sizeof(corrupt[0]); n++) {
        tables[id][4][leaf] = corrupt[n];
        assert(!kernel_user_valid(user_space_static(id)));
      }
      tables[id][4][leaf] = original;
    }
    for (uint64_t off = 0; off < a->text.mapping_end - a->text.start;
         off += EL0_APP_PAGE_SIZE)
      mapped(id, a->text.start + off, 0x100000 + off, false, true);
    for (uint64_t off = 0; off < a->constants.mapping_end - a->constants.start;
         off += EL0_APP_PAGE_SIZE)
      mapped(id, a->constants.start + off, 0x100000 +
          a->constants.payload_offset + off,
          false, false);
    for (vaddr_t va = a->text.mapping_end; va < EL0_APP_TEXT_TOP;
         va += EL0_APP_PAGE_SIZE)
      absent(id, va);
    for (vaddr_t va = a->constants.mapping_end; va < EL0_APP_RODATA_TOP;
         va += EL0_APP_PAGE_SIZE)
      absent(id, va);
    unsigned int unused = a->text.mapping_end / EL0_APP_PAGE_SIZE % 512;
    tables[id][4][unused] = tables[id][4][EL0_APP_TEXT_VA /
        EL0_APP_PAGE_SIZE % 512];
    assert(!kernel_user_valid(user_space_static(id)));
    tables[id][4][unused] = 0;
    absent(id, EL0_STACK_GUARD_VA);
    absent(id, EL0_STACK_TOP);
    absent(id, EL0_APP_DATA_TOP);
  }
  assert(mmu_user_mappings_ready());
  paddr_t end = layout.kernel.end;
  layout.kernel.end = KERNEL_IMAGE_LIMIT + EL0_APP_PAGE_SIZE;
  assert(!kernel_user_valid(user_space_static(0)));
  layout.kernel.end = end;
  layout.static_data[1].start = layout.static_data[0].start;
  assert(!kernel_user_valid(user_space_static(0)));
  layout.static_data[1].start = layout.static_data[0].end;
}

static void snapshot(void) {
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    memcpy(saved[id], mmu_context_user_space(id)->writable.alias,
        EL0_APP_DATA_BYTES);
    memcpy(saved_stacks[id], stacks[id], EL0_STACK_BYTES);
  }
}

static void unchanged(void) {
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    assert(!memcmp(saved[id], mmu_context_user_space(id)->writable.alias,
        EL0_APP_DATA_BYTES));
    assert(!memcmp(saved_stacks[id], stacks[id], EL0_STACK_BYTES));
  }
}

static void admission_and_copies(void) {
  const application_image_t *a = &application_image;
  assert(a->data_size > EL0_APP_PAGE_SIZE * 2 && a->bss.end > a->bss.start);
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    memset(mmu_context_user_space(id)->writable.alias, 0xa5,
        EL0_APP_DATA_BYTES);
    memset(stacks[id], 0x5a, EL0_STACK_BYTES);
  }
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    snapshot();
    assert(el0_context_start_application(test_reference(id), NULL));
    unsigned char *data = mmu_context_user_space(id)->writable.alias;
    assert(!memcmp(data, a->data_template, a->data_size));
    for (size_t i = a->data_size; i < EL0_APP_DATA_BYTES; i++)
      assert(data[i] == 0);
    for (size_t i = 0; i < EL0_STACK_BYTES; i++)
      assert(stacks[id][i] == 0);
    assert(!memcmp(saved[1U - id], mmu_context_user_space(1U -
        id)->writable.alias,
        EL0_APP_DATA_BYTES));
    assert(!memcmp(saved_stacks[1U - id], stacks[1U - id], EL0_STACK_BYTES));
    snapshot();
    el0_context_info_t before, after;
    exception_frame_t frame_before, frame_after;
    assert(el0_context_get_info(id, &before));
    assert(el0_context_get_frame(id, &frame_before));
    assert(!el0_context_start_application(test_reference(id), NULL));
    assert(el0_context_get_info(id, &after));
    assert(el0_context_get_frame(id, &frame_after));
    assert(!memcmp(&before, &after, sizeof(before)));
    assert(!memcmp(&frame_before, &frame_after, sizeof(frame_before)));
    unchanged();
    for (size_t i = 0; i < sizeof(observed); i++)
      observed[i] = (unsigned char)(i * 17 + (i >> 8) + id * 61);
    assert(user_memory_copy_to(id, EL0_APP_DATA_VA, observed, sizeof(observed)));
    assert(!memcmp(data, observed, sizeof(observed)));
    for (unsigned int page = 1; page < EL0_APP_DATA_PAGES; page++) {
      unsigned char crossing[19];
      size_t offset = page * EL0_APP_PAGE_SIZE - 7;
      assert(user_memory_copy_from(id, crossing, EL0_APP_DATA_VA + offset,
          sizeof(crossing)));
      assert(!memcmp(crossing, observed + offset, sizeof(crossing)));
      memset(crossing, 0x37, sizeof(crossing));
      assert(user_memory_copy_to(id, EL0_APP_DATA_VA + offset, crossing,
          sizeof(crossing)));
      memcpy(observed + offset, crossing, sizeof(crossing));
    }
    assert(!memcmp(data, observed, sizeof(observed)));
    memset(observed, 0xe3, sizeof(observed));
    assert(user_memory_copy_from(id, observed, EL0_APP_DATA_VA,
        sizeof(observed)));
    assert(!memcmp(data, observed, sizeof(observed)));
    snapshot();
    const vaddr_t rejected[] = {EL0_APP_DATA_TOP, EL0_STACK_GUARD_VA,
      EL0_STACK_TOP, a->text.start, a->text.end, a->constants.end,
      (vaddr_t)(uintptr_t)a->data_template, 0x100000 + a->data_offset,
      a->constants.mapping_end - 1,
          mmu_context_user_space(id)->writable.physical.start,
      mmu_context_user_space(1U - id)->writable.physical.start,
      (uintptr_t)mmu_context_user_space(1U - id)->writable.alias};
    for (unsigned int n = 0; n < sizeof(rejected) / sizeof(rejected[0]); n++) {
      unsigned char sentinel = 0xaa;
      assert(!user_memory_copy_from(id, &sentinel, rejected[n], 1));
      assert(sentinel == 0xaa);
      assert(!user_memory_copy_to(id, rejected[n], &sentinel, 1));
    }
    assert(!user_memory_copy_to(id, EL0_APP_DATA_TOP - 1, observed, 2));
    assert(!user_memory_copy_from(id, observed, EL0_APP_DATA_VA,
        EL0_APP_DATA_BYTES + 1));
    assert(!user_memory_copy_from(id, observed, a->constants.end - 1, 2));
    assert(!user_memory_copy_to(id, a->constants.start, observed, 1));
    assert(user_memory_copy_from(id, observed, a->constants.end - 1, 1));
    unchanged();
    assert(el0_context_reset(test_reference(id)));
    // A bad expected leaf prevents admission before any backing write.
    snapshot();
    unsigned int leaf = EL0_APP_DATA_VA / EL0_APP_PAGE_SIZE % 512 + 2;
    uint64_t original = tables[id][4][leaf];
    tables[id][4][leaf] = 0;
    assert(!el0_context_start_application(test_reference(id), NULL));
    assert(el0_context_get_info(id, &after));
    assert(after.state == EL0_CONTEXT_EMPTY && after.instance == 0);
    unchanged();
    tables[id][4][leaf] = original;
    memset(data, 0x93, EL0_APP_DATA_BYTES);
    assert(el0_context_start_application(test_reference(id), NULL));
    assert(el0_context_get_info(id, &after));
    assert(after.instance == before.instance + 1);
    assert(!memcmp(data, a->data_template, a->data_size));
    for (size_t i = a->data_size; i < EL0_APP_DATA_BYTES; i++)
      assert(data[i] == 0);
  }
}

// Negative construction must not clear any owner's registered table storage.
static uint64_t table_snapshot[2][KERNEL_USER_TABLES][MMU_TABLE_ENTRIES];
static void reject_description(unsigned int slot, const user_space_t *bad) {
  const user_space_t *good=user_space_static(slot);
  assert(!user_space_owned(bad));
  assert(!kernel_user_valid(bad));
  paddr_t instruction=UINT64_MAX;
  assert(!kernel_user_instruction_valid(bad, application_image.entry,
      &instruction) && instruction==UINT64_MAX);
  for (unsigned int i=0;i<2;i++)
    memcpy(table_snapshot[i], tables[i], sizeof(table_snapshot[i]));
  mmu_address_space_t original=*good->space;
  *users[slot]=(mmu_address_space_t){0};
  assert(!kernel_user_build(bad));
  mmu_address_space_t empty={0};
  assert(!memcmp(good->space, &empty, sizeof(empty)));
  *users[slot]=original;
  for (unsigned int i=0;i<2;i++)
    assert(!memcmp(table_snapshot[i], tables[i], sizeof(table_snapshot[i])));
  current_root=good->space->root_physical;
  el0_stack_probe_t probe;
  assert(!el0_stack_probe(bad, user_space_static(1U-slot), &probe));
  current_root=idle.root_physical;
}

static void ownership_descriptions(void) {
  assert(!user_space_owned(NULL) && !kernel_user_valid(NULL));
  assert(!kernel_user_build(NULL));
  for (unsigned int id=0;id<2;id++) {
    const user_space_t *good=user_space_static(id);
    const user_space_t *peer=user_space_static(1U-id);
    assert(user_space_owned(good) && kernel_user_valid(good));
    application_image_t foreign_image=*good->image;
    mmu_address_space_t foreign_space=*good->space;
    for (unsigned int n=0;n<16;n++) {
      user_space_t bad=*good;
      switch (n) {
        case 0: bad.image=&foreign_image; break;
        case 1: bad.image=NULL; break;
        case 2: bad.writable=peer->writable; break;
        case 3: bad.stack=peer->stack; break;
        case 4: bad.writable.alias++; break;
        case 5: bad.stack.alias=peer->stack.alias; break;
        case 6: bad.writable.physical.start++; break;
        case 7: bad.writable.physical.end-=MMU_PAGE_SIZE; break;
        case 8: bad.stack.physical.end=UINT64_MAX; break;
        case 9: bad.tables=peer->tables; break;
        case 10: bad.space=peer->space; break;
        case 11: bad.space=&foreign_space; break;
        case 12: bad.diagnostic.physical+=MMU_PAGE_SIZE; break;
        case 13: bad.diagnostic.range.start+=4; break;
        case 14: bad.diagnostic.executable=!bad.diagnostic.executable; break;
        case 15: bad.stack.physical.start=bad.writable.physical.start; break;
      }
      reject_description(id,&bad);
    }
    for (unsigned int n=0;n<5;n++) {
      mmu_table_ref_t original=refs[id][1];
      switch (n) {
        case 0: refs[id][1]=refs[1U-id][1]; break;
        case 1: refs[id][1].physical++; break;
        case 2: refs[id][1].physical+=MMU_PAGE_SIZE; break;
        case 3: refs[id][1].level=3; break;
        case 4: refs[id][1].entries=refs[id][0].entries; break;
      }
      reject_description(id,good);
      refs[id][1]=original;
    }
    mmu_address_space_t original=*good->space;
    users[id]->root_physical=peer->space->root_physical;
    assert(!kernel_user_valid(good));
    assert(!user_space_owned(good));
    users[id]->tables=peer->tables;
    assert(!kernel_user_valid(good)); // Self-consistent peer root/refs reject.
    *users[id]=original;
    users[id]->table_count--;
    assert(!kernel_user_valid(good));
    *users[id]=original;
    // A complete peer writable substitution remains unauthorized even when
    // the leaf descriptors are changed to agree with the supplied description.
    user_space_t substituted=*good;
    substituted.writable=peer->writable;
    unsigned int first=EL0_APP_DATA_VA/MMU_PAGE_SIZE%512;
    for (unsigned int p=0;p<EL0_APP_DATA_PAGES;p++) {
      uint64_t leaf=tables[id][4][first+p];
      tables[id][4][first+p]=(leaf & UINT64_C(0xfff0000000000fff)) |
          (peer->writable.physical.start+p*MMU_PAGE_SIZE);
      assert(!kernel_user_valid(&substituted));
      tables[id][4][first+p]=leaf;
    }
    const unsigned int leaves[]={0,
      EL0_APP_TEXT_VA/MMU_PAGE_SIZE%512,
      EL0_APP_RODATA_VA/MMU_PAGE_SIZE%512,
      EL0_APP_DATA_VA/MMU_PAGE_SIZE%512};
    const unsigned int bits[]={2,6,7,8,10,53,54};
    for (unsigned int p=0;p<4;p++) {
      uint64_t original_leaf=tables[id][4][leaves[p]];
      for (unsigned int b=0;b<sizeof(bits)/sizeof(bits[0]);b++) {
        tables[id][4][leaves[p]]=original_leaf^(1ULL<<bits[b]);
        assert(!kernel_user_valid(good));
      }
      tables[id][4][leaves[p]]=original_leaf;
    }
    paddr_t instruction;
    assert(kernel_user_instruction_valid(good,good->image->entry,&instruction));
    assert(!kernel_user_instruction_valid(good,good->image->text.end,&instruction));
    assert(!kernel_user_instruction_valid(good,good->image->constants.start,
        &instruction));
    assert(kernel_user_instruction_valid(good,good->diagnostic.range.start,
        &instruction)==!!ORGOS_DEVELOPMENT);
    current_root=good->space->root_physical;
    el0_stack_probe_t probe;
    assert(el0_stack_probe(good,peer,&probe) && probe.valid);
    assert(!el0_stack_probe(good,good,&probe));
    assert(!el0_stack_probe(good,NULL,&probe));
    current_root=idle.root_physical;
    assert(!el0_stack_probe(good,peer,&probe));
    assert(kernel_user_valid(good));
  }
  puts("User spaces: static provenance/image/aliases/registration/permissions/probes PASS");
}

static void ownership_consumers(void) {
  user_space_t *owner=(user_space_t *)user_space_static(0);
  const user_space_t *peer=user_space_static(1);
  process_ref_t reference=test_reference(0);
  el0_context_info_t before[2],after;
  exception_frame_t frames[2],frame;
  for (unsigned int n=0;n<5;n++) {
    user_space_t original=*owner;
    snapshot();
    for (unsigned int i=0;i<2;i++) {
      assert(el0_context_get_info(i,&before[i]));
      assert(el0_context_get_frame(i,&frames[i]));
    }
    switch (n) {
      case 0: owner->writable=peer->writable; break;
      case 1: owner->stack.alias=peer->stack.alias; break;
      case 2: owner->image=NULL; break;
      case 3: owner->tables=peer->tables; break;
      case 4: owner->diagnostic.executable=!owner->diagnostic.executable;
          break;
    }
    unsigned char byte=0xa5;
    assert(!el0_context_memory_space(0));
    assert(!user_memory_copy_from(0,&byte,EL0_APP_DATA_VA,1) && byte==0xa5);
    assert(!user_memory_copy_to(0,EL0_STACK_VA,&byte,1));
    assert(!el0_context_resume(reference));
    *owner=original;
    unchanged();
    for (unsigned int i=0;i<2;i++) {
      assert(el0_context_get_info(i,&after));
      assert(el0_context_get_frame(i,&frame));
      assert(!memcmp(&after,&before[i],sizeof(after)));
      assert(!memcmp(&frame,&frames[i],sizeof(frame)));
    }
  }
  // Rejected admission from an EMPTY owner preserves both backing and the
  // live peer; successful admission proves the rejected calls consumed no ID.
  assert(el0_context_reset(reference));
  user_space_t original=*owner;
  snapshot();
  assert(el0_context_get_info(1,&before[1]));
  assert(el0_context_get_frame(1,&frames[1]));
  process_ref_t created={17,19};
  owner->writable=peer->writable;
  assert(!el0_context_start_application((process_ref_t){0,0},&created));
  assert(created.slot==17 && created.instance==19);
  *owner=original;
  unchanged();
  assert(el0_context_empty(0));
  assert(el0_context_get_info(1,&after));
  assert(el0_context_get_frame(1,&frame));
  assert(!memcmp(&after,&before[1],sizeof(after)));
  assert(!memcmp(&frame,&frames[1],sizeof(frame)));
  assert(el0_context_start_application((process_ref_t){0,0},&created));
  assert(created.instance==before[1].instance+1);
  puts("User spaces: controlled-copy ownership/admission rollback/peer isolation PASS");
}

int main(void) {
  assert(application_image_valid());
  mappings();
  ownership_descriptions();
  admission_and_copies();
  ownership_consumers();
  snapshot();
  assert(!application_image_descriptor_valid(NULL));
  for (unsigned int n = 0; n < 12; n++) {
    application_image_t invalid = application_image;
    switch (n) {
      case 0: invalid.data_size = UINT64_MAX; break;
      case 1: invalid.data_offset = UINT64_MAX; break;
      case 2: invalid.text.mapping_end = EL0_APP_TEXT_TOP + 4096; break;
      case 3: invalid.constants.end = EL0_APP_RODATA_TOP + 1; break;
      case 4: invalid.bss.end = EL0_APP_DATA_TOP + 1; break;
      case 5: invalid.bss.start = EL0_APP_DATA_VA; break;
      case 6: invalid.text.backing++; break;
      case 7: invalid.data_template = NULL; break;
      case 8: invalid.writable.end -= EL0_APP_PAGE_SIZE; break;
      case 9: invalid.stack.end += EL0_APP_PAGE_SIZE; break;
      case 10: invalid.entry = invalid.text.end; break;
      case 11: invalid.payload_size++; break;
    }
    assert(!application_image_descriptor_valid(&invalid));
    unchanged();
  }
  puts("Application capacity: multi-page mapping/admission/copies PASS");
#ifdef INSTANCE_LIFETIME_TEST
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++)
    assert(el0_context_reset(test_reference(id)));
  instance_lifetime_test();
#endif
  return 0;
}

#ifdef RUNTIME_FACTORY_TEST
#include "native_factory_hardware.inc"
#endif

#ifndef RUNTIME_FACTORY_TEST
void *kernel_ram_pointer(paddr_t pa, size_t n) {
  (void)pa; (void)n; return NULL; // No allocator-backed RAM in this fixture.
}
#endif
