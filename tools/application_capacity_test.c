#include "process_reference_test.h"
#include "process_limits.h"
// Focused host check of actual mapping, admission and controlled-copy code.
// Only hardware/root and trusted address conversion boundaries are modeled.
// The temporary linked fixture supplies a real multi-page data template.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/application_image.h"
#include "../src/el0_context.h"
#include "../src/kernel_address.h"
#include "../src/kernel_map.h"
#include "../src/user_memory.h"
#include "../src/midi_resources.h"
#include "../src/midi_output.h"

static uint64_t tables[EL0_CONTEXT_COUNT][KERNEL_USER_TABLES][512]
    __attribute__((aligned(4096)));
static unsigned char stacks[EL0_CONTEXT_COUNT][EL0_STACK_BYTES]
    __attribute__((aligned(4096)));
static mmu_table_ref_t refs[EL0_CONTEXT_COUNT][KERNEL_USER_TABLES];
static mmu_address_space_t users[EL0_CONTEXT_COUNT];
static const mmu_address_space_t idle = {.root_physical = 0x210000};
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
  extern unsigned char __app_data0_start[], __app_data1_start[];
  return address(p, n, __app_payload_start, application_image.payload_size,
             0x100000, result) ||
      address(p, n, tables, sizeof(tables), 0x200000, result) ||
      address(p, n, stacks, sizeof(stacks), 0x2fc000, result) ||
      address(p, n, __app_data0_start, EL0_APP_DATA_BYTES, 0x2fe000, result) ||
      address(p, n, __app_data1_start, EL0_APP_DATA_BYTES,
             0x2fe000 + EL0_APP_DATA_BYTES, result);
}

void *el0_stack_backing(unsigned int id) {
  return id < EL0_CONTEXT_COUNT ? stacks[id] : NULL;
}

paddr_t el0_stack_physical(unsigned int id) {
  return id < EL0_CONTEXT_COUNT ?
      0x2fc000ULL + id * EL0_STACK_BYTES : UINT64_MAX;
}

bool mmu_enabled(void) { return true; }
bool el0_test_active(void) { return false; }
paddr_t mmu_current_root(void) { return current_root; }
bool mmu_kernel_valid(void) { return current_root == idle.root_physical; }
#ifdef INSTANCE_LIFETIME_TEST
bool mmu_activate_address_space(const mmu_address_space_t *space) {
  current_root = space->root_physical;
  return true;
}
bool mmu_restore_kernel_space(void) {
  current_root = idle.root_physical;
  return true;
}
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
const mmu_address_space_t *mmu_context_address_space(unsigned int id) {
  return id < EL0_CONTEXT_COUNT ? &users[id] : NULL;
}
bool mmu_user_mappings_ready(void) {
  return kernel_user_valid(&users[0], &layout, 0) &&
      kernel_user_valid(&users[1], &layout, 1);
}
bool mmu_user_mappings_live(void) { return mmu_user_mappings_ready(); }

static void mapped(unsigned int id, vaddr_t va, paddr_t pa, bool write,
    bool execute) {
  mmu_descriptor_info_t info;
  assert(mmu_space_inspect(&users[id], va, &info));
  assert(info.kind == MMU_DESC_PAGE && info.physical_address == pa);
  assert(info.access_permissions == (write ? 1U : 3U));
  assert(info.pxn && info.uxn == !execute && info.access_flag);
  assert(info.attr_index == MMU_ATTR_NORMAL_WB);
}

static void absent(unsigned int id, vaddr_t va) {
  mmu_descriptor_info_t info;
  assert(mmu_space_inspect(&users[id], va, &info));
  assert(info.kind == MMU_DESC_UNMAPPED);
}

static void mappings(void) {
  const application_image_t *a = &application_image;
  layout = (kernel_layout_t){
    .kernel = {0x80000, 0x2fe000 + 2 * EL0_APP_DATA_BYTES},
    .text = {0x81000, 0x90000}, .el0_text = {0x90000, 0x91000},
    .rodata = {0x91000, 0x140000}, .data = {0x140000, 0x141000},
    .bss = {0x141000, 0x2f8000}, .stack = {0x2f8000, 0x2fc000},
    .el0_stack = {{0x2fc000, 0x2fd000}, {0x2fd000, 0x2fe000}},
    .app_payload = {0x100000, 0x100000 + a->payload_size},
    .app_text = {0x100000, 0x100000 + a->text.mapping_end - a->text.start},
    .app_constants = {0x100000 + a->constants.payload_offset,
      0x100000 + a->constants.payload_offset +
          a->constants.mapping_end - a->constants.start},
    .app_data = {{0x2fe000, 0x2fe000 + EL0_APP_DATA_BYTES},
      {0x2fe000 + EL0_APP_DATA_BYTES, 0x2fe000 + 2 * EL0_APP_DATA_BYTES}}
  };
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    for (unsigned int t = 0; t < KERNEL_USER_TABLES; t++)
      refs[id][t] = (mmu_table_ref_t){tables[id][t],
        0x200000 + (id * KERNEL_USER_TABLES + t) * EL0_APP_PAGE_SIZE,
        t == 0 ? 1U : t == 2 || t == 4 ? 3U : 2U};
    assert(kernel_user_build(&users[id], refs[id], &layout, id));
    assert(kernel_user_valid(&users[id], &layout, id));
    for (unsigned int page = 0; page < EL0_APP_DATA_PAGES; page++) {
      uint64_t offset = page * EL0_APP_PAGE_SIZE;
      mapped(id, EL0_APP_DATA_VA + offset,
          application_data_physical(id) + offset, true, false);
      mapped(id, EL0_APP_DATA_VA + offset + EL0_APP_PAGE_SIZE - 1,
          application_data_physical(id) + offset + EL0_APP_PAGE_SIZE - 1,
          true, false);
      absent(id, application_data_physical(id) + offset);
      absent(id, application_data_physical(1U - id) + offset);
      unsigned int leaf = (EL0_APP_DATA_VA / EL0_APP_PAGE_SIZE + page) % 512;
      uint64_t original = tables[id][4][leaf];
      const uint64_t corrupt[] = {0, original ^ (1ULL << 54),
        original ^ (1ULL << 6), original + EL0_APP_PAGE_SIZE};
      for (unsigned int n = 0; n < sizeof(corrupt) / sizeof(corrupt[0]); n++) {
        tables[id][4][leaf] = corrupt[n];
        assert(!kernel_user_valid(&users[id], &layout, id));
      }
      tables[id][4][leaf] = original;
    }
    for (uint64_t off = 0; off < a->text.mapping_end - a->text.start;
         off += EL0_APP_PAGE_SIZE)
      mapped(id, a->text.start + off, layout.app_text.start + off, false, true);
    for (uint64_t off = 0; off < a->constants.mapping_end - a->constants.start;
         off += EL0_APP_PAGE_SIZE)
      mapped(id, a->constants.start + off, layout.app_constants.start + off,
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
    assert(!kernel_user_valid(&users[id], &layout, id));
    tables[id][4][unused] = 0;
    absent(id, EL0_STACK_GUARD_VA);
    absent(id, EL0_STACK_TOP);
    absent(id, EL0_APP_DATA_TOP);
  }
  assert(mmu_user_mappings_ready());
  paddr_t end = layout.kernel.end;
  layout.kernel.end = KERNEL_IMAGE_LIMIT + EL0_APP_PAGE_SIZE;
  assert(!kernel_user_valid(&users[0], &layout, 0));
  layout.kernel.end = end;
  layout.app_data[1].start = layout.app_data[0].start;
  assert(!kernel_user_valid(&users[0], &layout, 0));
  layout.app_data[1].start = layout.app_data[0].end;
}

static void snapshot(void) {
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    memcpy(saved[id], application_data_backing(id), EL0_APP_DATA_BYTES);
    memcpy(saved_stacks[id], stacks[id], EL0_STACK_BYTES);
  }
}

static void unchanged(void) {
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    assert(!memcmp(saved[id], application_data_backing(id), EL0_APP_DATA_BYTES));
    assert(!memcmp(saved_stacks[id], stacks[id], EL0_STACK_BYTES));
  }
}

static void admission_and_copies(void) {
  const application_image_t *a = &application_image;
  assert(a->data_size > EL0_APP_PAGE_SIZE * 2 && a->bss.end > a->bss.start);
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    memset(application_data_backing(id), 0xa5, EL0_APP_DATA_BYTES);
    memset(stacks[id], 0x5a, EL0_STACK_BYTES);
  }
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    snapshot();
    assert(el0_context_start_application(test_reference(id), NULL));
    unsigned char *data = application_data_backing(id);
    assert(!memcmp(data, a->data_template, a->data_size));
    for (size_t i = a->data_size; i < EL0_APP_DATA_BYTES; i++)
      assert(data[i] == 0);
    for (size_t i = 0; i < EL0_STACK_BYTES; i++)
      assert(stacks[id][i] == 0);
    assert(!memcmp(saved[1U - id], application_data_backing(1U - id),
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
      a->constants.mapping_end - 1, application_data_physical(id),
      application_data_physical(1U - id),
      (uintptr_t)application_data_backing(1U - id)};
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

int main(void) {
  assert(application_image_valid());
  mappings();
  admission_and_copies();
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
