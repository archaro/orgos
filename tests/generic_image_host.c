// Production descriptor validation, admission and controlled copies;
// synthetic roots/backing conversion only. No ordinary image is executed.
#include "context_fixture.h"
#include <stdarg.h>
#define application_data_backing descriptor_data_backing
#define application_data_physical descriptor_data_physical
#include "../src/application_image.c"
#undef application_data_backing
#undef application_data_physical
#include "generic_payload.inc"

void console_puts(const char *text) { fputs(text, stdout); }
void console_printf(const char *format, ...) {
  va_list args;
  va_start(args, format);
  vfprintf(stderr, format, args);
  va_end(args);
  abort(); // Any diagnostic failure is fatal in this fixture.
}
void mmu_get_info(mmu_info_t *info) {
  *info = (mmu_info_t){.ttbr0 = current_root, .ttbr1 = 0x4000,
      .tcr = MMU_TCR_DUAL_4K, .mair = MMU_MAIR_DEVICE_NC_WB};
}
bool mmu_kernel_valid(void) { return environment; }
#define checks memory_checks
#define unchanged memory_unchanged
#include "../src/console_user_memory.c"
#undef unchanged
#undef checks

static void pristine(unsigned int id) {
  const application_image_t *a = &application_image;
  exception_frame_t expected = {.elr = a->entry, .sp = a->stack.end,
                               .sp_el0 = a->stack.end};
  assert(!memcmp(&expected, &contexts[id].saved, sizeof(expected)));
  assert(contexts[id].info.state == EL0_CONTEXT_READY);
  for (unsigned int i = 0; i < 4096; i++) {
    assert(stacks[id][i] == 0);
    assert(data_pages[id][i] == (i < a->data_size ? a->data_template[i] : 0));
  }
}

int main(void) {
  assert(application_image_valid());
  const application_image_t *a = &application_image;
  // Corrupt copies of the real generated descriptor, leaving the trusted
  // production descriptor and application payload immutable.
#define BAD(field, value) do { \
  application_image_t bad = *a; bad.field = (value); \
  assert(!descriptor_valid(&bad)); \
} while (0)
  BAD(entry, a->text.end);
  BAD(entry, a->entry + 1);
  BAD(text.end, a->text.start);
  BAD(text.mapping_end, UINT64_MAX);
  BAD(constants.mapping_end, a->constants.start);
  BAD(constants.end, a->constants.start - 1);
  BAD(constants.backing, a->text.backing);
  BAD(constants.payload_offset, 0);
  BAD(data_offset, UINT64_MAX);
  BAD(data_size, UINT64_MAX);
  BAD(data_template, a->data_template - 1);
  BAD(payload_size, a->payload_size - 1);
  BAD(bss.start, a->data_start - 1);
  BAD(bss.end, EL0_APP_DATA_TOP + 1);
  BAD(writable.end, EL0_APP_DATA_TOP - 1);
  BAD(stack.end, EL0_STACK_TOP - 1);
#undef BAD
  for (unsigned int id = 0; id < 2; id++) {
    unsigned int peer = 1 - id;
    assert(el0_context_start_application(peer));
    memset(data_pages[id], 0xa5, 4096);
    memset(stacks[id], 0x5a, 4096);
    fixture_capture();
    assert(el0_context_start_application(id));
    pristine(id);
    assert(!memcmp(fixture_saved.data[peer], data_pages[peer], 4096));
    assert(!memcmp(fixture_saved.stacks[peer], stacks[peer], 4096));
    assert(!memcmp(&fixture_saved.slots[peer], &contexts[peer], sizeof(el0_slot_t)));
    fixture_capture();
    assert(!el0_context_start_application(id));
    assert(!el0_context_start_application(2));
    fixture_unchanged();
    assert(el0_context_reset(id));
    bad_backing = true;
    fixture_capture();
    assert(!el0_context_start_application(id));
    fixture_unchanged();
    bad_backing = false;
    assert(el0_context_start_application(id));
    pristine(id);
    unsigned char page[4096];
    memset(page, 0x71, sizeof(page));
    assert(user_memory_copy_to(id, a->writable.start, page, sizeof(page)));
    assert(user_memory_copy_from(id, page, a->writable.start, sizeof(page)));
    assert(user_memory_copy_to(id, a->stack.start, page, sizeof(page)));
    assert(user_memory_copy_from(id, page, a->stack.start, sizeof(page)));
    if (a->constants.start == a->constants.end) {
      for (unsigned int i = 0; i < 4096; i++) {
        assert(!user_memory_copy_from(id, page, a->constants.start + i, 1));
        assert(!user_memory_copy_to(id, a->constants.start + i, page, 1));
      }
    } else {
      assert(user_memory_copy_from(id, page, a->constants.start, 1));
    }
    assert(el0_context_reset(id) && el0_context_reset(peer));
  }
  mmu_get_info(&saved_mmu);
  application_tests(); // Includes target READY copy cases; never resumes app.
  assert(!failures && reset_all());
  puts("PASS: production generic descriptor, 16 negatives, both admissions, "
       "READY copies, full scrubbing and transactional peer preservation");
  return 0;
}
