#include "process_refs.h"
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
#include "../src/page.h"
#include "../src/kernel_roots.h"
#include "../src/syscall_abi.h"

// Two borrowed spaces are a bounded mapping-test policy, not process slots.
#define MAPPING_WITNESSES 2U
static user_space_ref_t mapping_owners[MAPPING_WITNESSES];
static user_space_borrow_t mapping_borrows[MAPPING_WITNESSES];
static uint64_t *tables[MAPPING_WITNESSES][KERNEL_USER_TABLES];
static mmu_table_ref_t *refs[MAPPING_WITNESSES];
static mmu_address_space_t *users[MAPPING_WITNESSES];
static const user_space_t *mapping_space(unsigned int n) {
  assert(n<MAPPING_WITNESSES && mapping_borrows[n].space);
  return mapping_borrows[n].space;
}
static mmu_address_space_t idle = {.root_physical = 0x210000};
static paddr_t current_root = 0x210000;
static bool native_irq_enabled = true, native_rx_empty = true;
static bool native_rx_ready;
static unsigned int native_rx_checks, native_rx_arrival_check;
bool uart_rx_ready(void) {
  native_rx_checks++;
  if (native_rx_arrival_check && native_rx_checks>=native_rx_arrival_check) native_rx_ready=true;
  return native_rx_ready;
}
static midi_status_t native_midi_readable=MIDI_STATUS_EMPTY;
midi_status_t midi_port_readable(const midi_port_handle_t *handle) {
  assert(handle->active); return native_midi_readable;
}
static bool native_mappings_available = true, native_entry_enabled;
static bool native_translation_available = true, native_diagnostic_active;
static uint64_t native_now, native_entries;
static uint64_t native_boot_time;
static uint64_t native_syscall_operation = SYSCALL_NOP, native_syscall_argument;
static bool native_arguments_override;
static uint64_t native_arguments_tail[5];
static bool native_midi_backend;
static unsigned int native_midi_references;
static uint64_t native_user_tp_seen, native_user_tp_written;
static uint64_t native_counter, native_deadline, native_control=2;
static uint64_t native_frequency=1000000, native_entry_ticks;
static bool native_preempt_entry;
static exception_frame_t native_trap_frame;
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
  extern bool native_factory_pointer(const void *, size_t, paddr_t *);
  if (native_factory_pointer(p, n, result)) return true;
  return address(p,n,__application_storage_start,
      (uintptr_t)__application_storage_end-(uintptr_t)__application_storage_start,
      0x100000,result);
}

bool mmu_enabled(void) { return true; }
bool el0_test_active(void) { return native_diagnostic_active; }
paddr_t mmu_current_root(void) { return current_root; }
bool mmu_kernel_valid(void) {
  extern bool native_registry_valid(void);
  return native_registry_valid();
}
bool uart_rx_discard_pending(void) { return native_rx_empty; }
uint64_t timer_now_us(void) { return native_now; }
uint64_t timer_uptime_us(void) { return native_now-native_boot_time; }
bool midi_port_definition_release(unsigned int id,uint32_t serial) {
  if (native_midi_backend) {
    assert(id==0 && serial==1 && native_midi_references);
    native_midi_references--; return true;
  }
  (void)id;(void)serial;assert(!"unexpected definition retention");return false;
}
midi_status_t midi_port_close(midi_port_handle_t *h) {
  if (native_midi_backend && h->active) { h->active=false; return MIDI_STATUS_OK; }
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


// Only the CPU/assembly boundary is modeled. Real entry publication, timer
// arming, synchronous capture, root restoration and syscall claims are used.
extern exception_frame_t *el0_context_enter(exception_frame_t *kernel,
    uint64_t *user_tp);
uint64_t el0_context_switch(void) {
  assert(native_entry_enabled);
  extern char __text_start[], __stack_top[];
  exception_frame_t kernel = {.spsr=5,.elr=(uintptr_t)__text_start,
      .sp=(uintptr_t)__stack_top};
  native_irq_enabled = false;
  uint64_t user_tp;
  exception_frame_t frame = *el0_context_enter(&kernel, &user_tp);
  native_user_tp_seen = user_tp;
  native_counter+=native_entry_ticks;
  native_entries++;
  if (native_preempt_entry) {
    frame.vector=9; frame.esr=0;
    frame.spsr=(frame.spsr&~UINT64_C(0xf0000000))|UINT64_C(0xa0000000);
    frame.x[19]=UINT64_C(0xdeadbeef12345678); frame.x[30]=~frame.x[19];
    native_trap_frame=frame;
    execution_watchdog_irq(&frame);
    exception_frame_t expected;
    assert(el0_context_handle_interrupt(&frame,&expected,native_user_tp_written));
    assert(!memcmp(&frame,&expected,sizeof(frame)));
  } else {
    frame.vector=8; frame.esr=(0x15ULL<<26)|(1ULL<<25)|SYSCALL_SVC;
    frame.x[8]=native_syscall_operation; frame.x[0]=native_syscall_argument;
    if (native_arguments_override)
      for (unsigned int n=1;n<6;n++) frame.x[n]=native_arguments_tail[n-1];
    native_trap_frame=frame;
    assert(el0_context_handle_exception(&frame,native_user_tp_written));
  }
  native_irq_enabled = true;
  return 0;
}
void exception_panic(uint64_t vector, uint64_t esr, uint64_t pc,
    uint64_t far, uint64_t spsr) {
  (void)vector; (void)esr; (void)pc; (void)far; (void)spsr; abort();
}
// Capacity-only checks never enter EL0, but admission shares start code.
bool execution_timer_irqs_enabled(void) { return native_irq_enabled; }
bool execution_timer_init(void) { return true; }
uint64_t execution_timer_frequency(void) { return native_frequency; }
uint64_t execution_timer_now(void) { return native_counter; }
uint64_t execution_timer_control(void) {
  return native_control | ((native_control&1) && native_counter>=native_deadline ? 4 : 0);
}
void execution_timer_stop(void) { native_control=2; }
void execution_timer_start(uint64_t deadline) { native_deadline=deadline; native_control=1; }
uint64_t kernel_irq_lock(void) {
  uint64_t flags = native_irq_enabled ? 0 : 0x80;
  native_irq_enabled = false;
  return flags;
}
void kernel_irq_unlock(uint64_t flags) { native_irq_enabled = !(flags & 0x80); }
const mmu_address_space_t *mmu_kernel_address_space(void) { return &idle; }
bool mmu_user_mappings_ready(void) {
  return native_mappings_available && mmu_kernel_valid();
}
bool mmu_user_mappings_live(void) { return mmu_user_mappings_ready(); }
bool mmu_inspect(uint64_t va, mmu_descriptor_info_t *result) {
  extern const mmu_address_space_t *native_selected_space(void);
  return mmu_space_inspect(native_selected_space(),va,result);
}
void mmu_get_info(mmu_info_t *info) {
  *info=(mmu_info_t){.ttbr0=mmu_current_root(),.tcr=MMU_TCR_DUAL_4K,
      .mair=MMU_MAIR_DEVICE_NC_WB,.sctlr=0x81005,.ttbr1=0x220000};
}
bool mmu_translate_user(uint64_t va, bool write, mmu_translation_t *result) {
  if (!native_translation_available) return false;
  mmu_descriptor_info_t info;
  if (va >= KERNEL_BASE) {
    *result=(mmu_translation_t){.virtual_address=va,.fault=true,
      .fault_status=0xf};return true;
  }
  if (!mmu_inspect(va, &info)) return false;
  bool fault=info.kind == MMU_DESC_UNMAPPED ||
      (write && info.access_permissions != 1U);
  *result=(mmu_translation_t){.virtual_address=va, .fault=fault,
      .physical_address=fault ? 0 : info.physical_address,
      .fault_status=fault ? (info.kind == MMU_DESC_UNMAPPED ?
          4U + info.level : 12U + info.level) : 0};
  return true;
}

void native_accounting_expect(uint64_t live,uint64_t retained,uint64_t quarantined,uint64_t unadmitted) {
  user_space_accounting_t a;page_stats_t pages;
  assert(user_space_get_accounting(&a) && page_get_stats(&pages));
  assert(a.live_pages==live && a.retained_pages==retained &&
      a.quarantined_pages==quarantined && a.unadmitted_pages==unadmitted &&
      a.pages==live+retained+quarantined+unadmitted &&
      a.pages<=pages.allocated_pages && a.metadata_bytes>sizeof(a));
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

static void mapping_acquire(void) {
  for (unsigned int n=0;n<MAPPING_WITNESSES;n++) {
    assert(user_space_create(test_application(),USER_SPACE_APPLICATION,&mapping_owners[n])==USER_SPACE_OK);
    assert(user_space_borrow(mapping_owners[n],&mapping_borrows[n]));
    const user_space_t *d=mapping_borrows[n].space;
    refs[n]=(mmu_table_ref_t *)d->tables;
    users[n]=(mmu_address_space_t *)d->space;
    for (unsigned int t=0;t<KERNEL_USER_TABLES;t++) tables[n][t]=refs[n][t].entries;
  }
}
static void mapping_release(void) {
  for (unsigned int n=0;n<MAPPING_WITNESSES;n++) {
    assert(user_space_return(mapping_borrows[n]));
    assert(user_space_destroy(mapping_owners[n])==USER_SPACE_OK);
    mapping_borrows[n]=(user_space_borrow_t){0};
    mapping_owners[n]=(user_space_ref_t){0};
  }
}
static void native_process_setup(void) {
  layout = (kernel_layout_t){
    .kernel = {0x80000, 0x2fc000},
    .text = {0x81000, 0x90000}, .el0_text = {0x90000, 0x91000},
    .rodata = {0x91000, 0x140000}, .data = {0x140000, 0x141000},
    .bss = {0x141000, 0x2f8000}, .stack = {0x2f8000, 0x2fc000},
    .application_storage = {0x100000,0x100000+(uintptr_t)__application_storage_end-
        (uintptr_t)__application_storage_start}
  };
  assert(user_space_init(&layout));
  extern void native_factory_registry_init(void);
  native_factory_registry_init();
  physmem_map_t memory={.bank_count=1,.reservation_count=1,
      .banks={{0,0x350000}},.reservations={{0,0x310000,PHYSMEM_RESERVED_KERNEL}}};
  assert(page_init(&memory));
  assert(kernel_roots_current()->count==1);
  page_stats_t empty;assert(page_get_stats(&empty) && !empty.allocated_pages);
  assert(execution_watchdog_init());
}
static void mappings(void) {
  native_process_setup();
  const application_image_t *a = &test_application()->image;
  mapping_acquire();
  native_accounting_expect(0,0,0,20);
  for (unsigned int id = 0; id < MAPPING_WITNESSES; id++) {
    assert(kernel_user_valid(mapping_space(id)));
    for (unsigned int page = 0; page < EL0_APP_DATA_PAGES; page++) {
      uint64_t offset = page * EL0_APP_PAGE_SIZE;
      mapped(id, EL0_APP_DATA_VA + offset,
          mapping_space(id)->writable.physical.start + offset, true,
              false);
      mapped(id, EL0_APP_DATA_VA + offset + EL0_APP_PAGE_SIZE - 1,
          mapping_space(id)->writable.physical.start + offset +
              EL0_APP_PAGE_SIZE - 1,
          true, false);
      absent(id, mapping_space(id)->writable.physical.start + offset);
      absent(id, mapping_space(1U - id)->writable.physical.start +
          offset);
      unsigned int leaf = (EL0_APP_DATA_VA / EL0_APP_PAGE_SIZE + page) % 512;
      uint64_t original = tables[id][4][leaf];
      const uint64_t corrupt[] = {0, original ^ (1ULL << 54),
        original ^ (1ULL << 6), original + EL0_APP_PAGE_SIZE};
      for (unsigned int n = 0; n < sizeof(corrupt) / sizeof(corrupt[0]); n++) {
        tables[id][4][leaf] = corrupt[n];
        assert(!kernel_user_valid(mapping_space(id)));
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
    assert(!kernel_user_valid(mapping_space(id)));
    tables[id][4][unused] = 0;
    absent(id, EL0_STACK_GUARD_VA);
    absent(id, EL0_STACK_TOP);
    absent(id, EL0_APP_DATA_TOP);
  }
  assert(mmu_user_mappings_ready());
  paddr_t end = layout.kernel.end;
  layout.kernel.end = KERNEL_IMAGE_LIMIT + EL0_APP_PAGE_SIZE;
  assert(!kernel_user_valid(mapping_space(0)));
  layout.kernel.end = end;
  layout.stack.end-=MMU_PAGE_SIZE;
  assert(!kernel_user_valid(mapping_space(0)));
  layout.stack.end+=MMU_PAGE_SIZE;
}

static void snapshot(void) {
  for (unsigned int id=0;id<2;id++) {
    const user_space_t *space=el0_context_slot_space(id);
    if (!space) continue;
    memcpy(saved[id],space->writable.alias,EL0_APP_DATA_BYTES);
    memcpy(saved_stacks[id],space->stack.alias,EL0_STACK_BYTES);
  }
}
static void unchanged(void) {
  for (unsigned int id=0;id<2;id++) {
    const user_space_t *space=el0_context_slot_space(id);
    if (!space) continue;
    assert(!memcmp(saved[id],space->writable.alias,EL0_APP_DATA_BYTES));
    assert(!memcmp(saved_stacks[id],space->stack.alias,EL0_STACK_BYTES));
  }
}
static void admission_and_copies(void) {
  const application_image_t *a=&test_application()->image;
  for (unsigned int id=0;id<2;id++)
    assert(el0_context_create_application(id,test_application(),NULL)==PROCESS_OK);
  for (unsigned int id=0;id<2;id++)
    assert(el0_context_launch(test_reference(id))==PROCESS_OK);
  for (unsigned int id=0;id<2;id++) {
    const user_space_t *space=el0_context_slot_space(id);
    const user_space_t *peer=el0_context_slot_space(1U-id);
    assert(space && peer && space->space!=peer->space &&
        space->writable.alias!=peer->writable.alias &&
        space->stack.alias!=peer->stack.alias && space->image==peer->image);
    assert(!memcmp(space->writable.alias,a->data_template,a->data_size));
    snapshot();
    process_ref_t sentinel={7,9};
    assert(el0_context_create_application(id,test_application(),&sentinel)==PROCESS_REJECTED);
    assert(sentinel.slot==7 && sentinel.instance==9);unchanged();
    for (unsigned int n=0;n<EL0_APP_DATA_BYTES;n++)observed[n]=(unsigned char)n;
    assert(user_memory_copy_to(id,EL0_APP_DATA_VA,observed,sizeof(observed)));
    assert(!memcmp(space->writable.alias,observed,sizeof(observed)));
    for (unsigned int page=1;page<4;page++) {
      unsigned char crossing[19];
      unsigned int offset=page*4096-7;
      assert(user_memory_copy_from(id,crossing,EL0_APP_DATA_VA+offset,19));
      assert(!memcmp(crossing,observed+offset,19));
    }
    snapshot();
    const vaddr_t denied[]={a->text.start,a->constants.end,
        space->writable.physical.start,peer->writable.physical.start,
        (uintptr_t)peer->writable.alias,space->stack.physical.start,
        peer->stack.physical.start,EL0_APP_DATA_TOP,EL0_STACK_GUARD_VA};
    for (unsigned int n=0;n<sizeof(denied)/sizeof(denied[0]);n++) {
      unsigned char byte=0xaa;
      assert(!user_memory_copy_from(id,&byte,denied[n],1) && byte==0xaa);
      assert(!user_memory_copy_to(id,denied[n],&byte,1));
    }
    assert(!user_memory_copy_to(id,a->constants.start,observed,1));
    assert(!user_memory_copy_from(id,observed,a->constants.end-1,2));
    assert(!user_memory_copy_to(id,EL0_APP_DATA_TOP-1,observed,2));
    unchanged();
    assert(el0_context_destroy(test_reference(id))==PROCESS_REJECTED);
  }
}

// Negative construction must not clear any owner's registered table storage.
static uint64_t table_snapshot[2][KERNEL_USER_TABLES][MMU_TABLE_ENTRIES];
static void reject_description(unsigned int slot, const user_space_t *bad) {
  const user_space_t *good=mapping_space(slot);
  assert(!user_space_owned(bad));
  assert(!kernel_user_valid(bad));
  paddr_t instruction=UINT64_MAX;
  assert(!kernel_user_instruction_valid(bad, test_application()->image.entry,
      &instruction) && instruction==UINT64_MAX);
  for (unsigned int i=0;i<2;i++) for (unsigned int t=0;t<KERNEL_USER_TABLES;t++)
    memcpy(table_snapshot[i][t], tables[i][t], MMU_PAGE_SIZE);
  mmu_address_space_t original=*good->space;
  *users[slot]=(mmu_address_space_t){0};
  assert(!kernel_user_build(bad));
  mmu_address_space_t empty={0};
  assert(!memcmp(good->space, &empty, sizeof(empty)));
  *users[slot]=original;
  for (unsigned int i=0;i<2;i++) for (unsigned int t=0;t<KERNEL_USER_TABLES;t++)
    assert(!memcmp(table_snapshot[i][t], tables[i][t], MMU_PAGE_SIZE));
  current_root=good->space->root_physical;
  el0_stack_probe_t probe;
  assert(!el0_stack_probe(bad, &probe));
  current_root=idle.root_physical;
}

static void ownership_descriptions(void) {
  assert(!user_space_owned(NULL) && !kernel_user_valid(NULL));
  assert(!kernel_user_build(NULL));
  for (unsigned int id=0;id<2;id++) {
    const user_space_t *good=mapping_space(id);
    const user_space_t *peer=mapping_space(1U-id);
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
    assert(mmu_activate_borrowed_space(mapping_borrows[id]));
    el0_stack_probe_t probe;
    assert(el0_stack_probe(good,&probe) && probe.valid && el0_stack_peer_probe(good,peer));
    assert(!el0_stack_peer_probe(good,good));
    assert(el0_stack_probe(good,&probe));
    assert(mmu_restore_kernel_space());
    assert(!el0_stack_probe(good,&probe));
    assert(kernel_user_valid(good));
  }
  puts("User spaces: allocator-ledger provenance/image/aliases/registration/permissions/probes PASS");
}

static void ownership_consumers(void) {
  user_space_t *owner=(user_space_t *)el0_context_slot_space(0);
  const user_space_t *peer=el0_context_slot_space(1);
  for (unsigned int n=0;n<5;n++) {
    user_space_t original=*owner;
    snapshot();
    switch(n) {
      case 0:owner->writable=peer->writable;break;
      case 1:owner->stack.alias=peer->stack.alias;break;
      case 2:owner->image=NULL;break;
      case 3:owner->tables=peer->tables;break;
      case 4:owner->diagnostic.executable=!owner->diagnostic.executable;break;
    }
    unsigned char byte=0x93;
    assert(!el0_context_user_memory_ready(0));
    assert(!user_memory_copy_to(0,EL0_STACK_VA,&byte,1));
    assert(!el0_context_resume(test_reference(0)));
    *owner=original;unchanged();
  }
  puts("Process-owned copies: exact association, peer backing and immutable policy PASS");
}

int process_mapping_checks(void) {
  assert(application_catalogue_init());
  assert(application_image_valid(&test_application()->image));
  mappings();
  ownership_descriptions();
  mapping_release();
  native_accounting_expect(0,0,0,0);
  admission_and_copies();
  native_accounting_expect(20,0,0,0);
  ownership_consumers();
  snapshot();
  assert(!application_image_descriptor_valid(test_application(),NULL));
  for (unsigned int n = 0; n < 12; n++) {
    application_image_t invalid = test_application()->image;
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
    assert(!application_image_descriptor_valid(test_application(),&invalid));
    unchanged();
  }
  puts("Application capacity: multi-page mapping/admission/copies PASS");
  assert(el0_context_terminate(test_reference(1)));
  native_accounting_expect(10,10,0,0);
  for (unsigned int id=0;id<2;id++) assert(native_retire(test_reference(id)));
  native_accounting_expect(0,0,0,0);
  return 0;
}

#include "memory_hardware_model.inc"
