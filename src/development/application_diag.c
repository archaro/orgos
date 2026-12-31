#include "execution_watchdog_diag.h"
#include "development.h"
#include "el0_diag_owner.h"
#include "process_limits.h"
#include "application_diag.h"
#include "application_image.h"
#include "console_output.h"
#include "el0_context.h"
#include "el0_context_diag.h"
#include "el0_diag_support.h"
#include "el0_test.h"
#include "kernel_address.h"
#include "string.h"
#include "user_memory.h"

static unsigned int checks, failures;

static void check(bool ok, unsigned int id, const char *what) {
  checks++;
  if (!ok) {
    failures++;
    console_printf("Application mapping FAIL: context %u, %s\n", id, what);
  }
}

static bool translation(vaddr_t va, paddr_t pa, bool write, bool allowed,
    bool absent) {
  mmu_translation_t t;
  if (!mmu_translate_user(va, write, &t))
    return false;
  if (allowed)
    return !t.fault && t.physical_address == pa;
  return t.fault && (absent ? t.fault_status >= 4 && t.fault_status <= 7 :
                    t.fault_status >= 13 && t.fault_status <= 15);
}

static void absent(unsigned int id, vaddr_t start, vaddr_t end) {
  for (vaddr_t va = start; va < end; va += MMU_PAGE_SIZE) {
    mmu_descriptor_info_t info;
    check(mmu_inspect(va, &info) && info.kind == MMU_DESC_UNMAPPED &&
          translation(va, 0, false, false, true) &&
          translation(va + MMU_PAGE_SIZE - 1U, 0, true, false, true),
          id, "unmapped extent: descriptor + translation fault");
  }
}

static void mapped(unsigned int id, vaddr_t start, vaddr_t end,
    paddr_t pa, bool writable, bool executable) {
  console_printf("  Context %u VA [0x%llx,0x%llx) PA [0x%llx,0x%llx) "
      "%s/%s\n", id, (unsigned long long)start, (unsigned long long)end,
      (unsigned long long)pa, (unsigned long long)(pa + end - start),
      writable ? "RW" : "RO", executable ? "X" : "XN");
  for (vaddr_t va = start; va < end; va += MMU_PAGE_SIZE) {
    paddr_t physical = pa + va - start;
    mmu_descriptor_info_t info;
    check(mmu_inspect(va, &info) && info.kind == MMU_DESC_PAGE &&
        info.physical_address == physical && info.access_flag && info.pxn &&
        info.uxn == !executable &&
        info.access_permissions == (writable ? 1U : 3U) &&
        info.attr_index == MMU_ATTR_NORMAL_WB &&
        ((info.leaf_descriptor >> 8) & 3U) == 3U,
        id, "leaf PA/AP/AF/PXN/UXN/WB/shareability");
    for (unsigned int last = 0; last < 2U; last++) {
      uint64_t offset = last ? MMU_PAGE_SIZE - 1U : 0;
      check(translation(va + offset, physical + offset, false, true, false) &&
            translation(va + offset, physical + offset, true, writable,
                        false), id, "first/last byte EL0 permissions");
    }
    vaddr_t high;
    bool alias = kernel_ram_address(physical, MMU_PAGE_SIZE, &high);
    mmu_translation_t t;
    check(alias && mmu_inspect(high, &info) && info.pxn && info.uxn &&
        info.access_permissions == (writable ? 0U : 2U) &&
        mmu_translate(high, &t) && !t.fault &&
        t.physical_address == physical &&
        translation(high, 0, false, false, false),
        id, "privileged high alias permissions");
  }
}

static bool filled(unsigned int id, unsigned char value) {
  const unsigned char *p = el0_context_slot_space(id)->writable.alias;
  for (size_t i = 0; i < EL0_APP_DATA_BYTES; i++)
    if (p[i] != value)
      return false;
  return true;
}

static void descriptor_test(void) {
  check(!application_image_descriptor_valid(development_application(),NULL), 0,
        "NULL descriptor rejected");
  for (unsigned int n = 0; n < 12U; n++) {
    application_image_t invalid = development_application()->image;
    switch (n) {
      case 0: invalid.text.end = EL0_APP_TEXT_TOP + 1U; break;
      case 1: invalid.text.mapping_end = invalid.text.start; break;
      case 2: invalid.constants.capacity_end++; break;
      case 3: invalid.data_size = UINT64_MAX; break;
      case 4: invalid.data_offset = UINT64_MAX; break;
      case 5: invalid.bss.end = EL0_APP_DATA_TOP + 1U; break;
      case 6: invalid.writable.end -= EL0_APP_PAGE_SIZE; break;
      case 7: invalid.stack.end += EL0_APP_PAGE_SIZE; break;
      case 8: invalid.entry = invalid.text.end; break;
      case 9: invalid.text.backing++; break;
      case 10: invalid.payload_size++; break;
      case 11: invalid.data_template = NULL; break;
    }
    check(!application_image_descriptor_valid(development_application(),&invalid), 0,
          "malformed/oversized descriptor copy rejected");
  }
  check(application_image_valid(&development_application()->image), 0, "immutable descriptor preserved");
}

static void reuse_test(void) {
  if (!el0_diag_contexts_empty()) return;
  extern char __el0_text_start[];
  exception_frame_t initial={.elr=(uintptr_t)__el0_text_start,
      .sp=EL0_STACK_TOP,.sp_el0=EL0_STACK_TOP};
  for (unsigned int id=0;id<2;id++)
    check(el0_context_create_diagnostic(id,development_application(),&initial,diagnostic_created(id)) ==
        PROCESS_OK,id,"construct diagnostic owner");
  if (!el0_context_slot_space(0) || !el0_context_slot_space(1)) goto cleanup;
  for (unsigned int id=0;id<2;id++) {
    unsigned int peer=(id ? 0U : 1U);
    memset(el0_context_slot_space(peer)->writable.alias,0x5a,EL0_APP_DATA_BYTES);
    memset(el0_context_slot_space(id)->writable.alias,0x3c,EL0_APP_DATA_BYTES);
    check(el0_context_create_diagnostic(id,development_application(),&initial,NULL) == PROCESS_REJECTED &&
        filled(id,0x3c) && filled(peer,0x5a),id,"occupied creation atomicity");
    check(diagnostic_retire(id) &&
        el0_context_create_diagnostic(id,development_application(),&initial,diagnostic_created(id)) ==
            PROCESS_OK && filled(id,0) && filled(peer,0x5a),id,
        "explicit destruction and fresh diagnostic initialization");
    unsigned char byte=0x91;
    check(!user_memory_copy_to(id,EL0_APP_DATA_VA,&byte,1),id,
        "diagnostic data remains outside copied-memory contract");
  }
cleanup:
  for (unsigned int id=0;id<2;id++)
    check(diagnostic_retire(id),id,"explicit termination/reclamation/destruction");
  console_printf("Application backing/admission test: %s\n",
      failures ? "FAIL" : "PASS");
}

void application_mapping_test(void) {
  checks = failures = 0;
  if (!el0_diag_idle_ready()) {
    console_puts("Application mapping test refused: require idle mappings.\n");
    return;
  }
  paddr_t text, constants, template;
  const application_image_t *a = &development_application()->image;
  if (!application_image_valid(&development_application()->image) ||
      !kernel_pointer_physical(a->text.backing, 1, &text) ||
      !kernel_pointer_physical(a->constants.backing, 1, &constants) ||
      (a->data_size && !kernel_pointer_physical(
          a->data_template, a->data_size, &template))) {
    console_puts("Application mapping test: FAIL (descriptor)\n");
    return;
  }
  descriptor_test();
  for (unsigned int id=0;id<PROCESS_CAPACITY;id++) {
    if (el0_context_create_fatal_application(id,development_application(),diagnostic_created(id)) != PROCESS_OK) {
      check(false,id,"create mapping-test process");
      for (unsigned int n=0;n<PROCESS_CAPACITY;n++) diagnostic_retire(n);
      return;
    }
  }
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    unsigned int before = failures;
    const user_space_t *space = el0_context_slot_space(id);
    bool selected = el0_context_launch(diagnostic_reference(id)) == PROCESS_OK &&
        mmu_activate_process_space(diagnostic_reference(id));
    check(selected, id, "select sealed user root");
    if (selected) {
      mapped(id, a->text.start, a->text.mapping_end, text, false, true);
      mapped(id, a->constants.start, a->constants.mapping_end,
             constants, false, false);
      mapped(id, EL0_APP_DATA_VA, EL0_APP_DATA_TOP,
             space->writable.physical.start, true, false);
      mapped(id, EL0_STACK_VA, EL0_STACK_TOP,
             space->stack.physical.start, true, false);
      absent(id, EL0_STACK_GUARD_VA, EL0_STACK_VA);
      absent(id, EL0_STACK_TOP, EL0_APP_TEXT_VA);
      absent(id, a->text.mapping_end, EL0_APP_TEXT_TOP);
      absent(id, a->constants.mapping_end, EL0_APP_RODATA_TOP);
      absent(id, EL0_APP_DATA_TOP, EL0_APP_DATA_TOP + MMU_PAGE_SIZE);
      for (unsigned int owner = 0; owner < EL0_CONTEXT_COUNT; owner++) {
        paddr_t pa = el0_context_slot_space(owner)->writable.physical.start;
        absent(id, pa, pa + EL0_APP_DATA_BYTES);
        pa = el0_context_slot_space(owner)->stack.physical.start;
        absent(id, pa, pa + MMU_PAGE_SIZE);
      }
      if (a->data_size)
        absent(id, template, template + MMU_PAGE_SIZE);
      absent(id, 0x80000, 0x81000);
      absent(id, 0xfe000000, 0xfe001000);
      absent(id, 0x600000000, 0x600001000);
    }
    if (!mmu_restore_kernel_space())
      exception_panic(4, 0, (uintptr_t)application_mapping_test, 0, 5);
    check(el0_diag_idle_ready(), id, "restore empty idle root");
    console_printf("Application mappings context %u: %s\n", id,
                   failures == before ? "PASS" : "FAIL");
  }
  const user_space_t *first = el0_context_slot_space(0);
  const user_space_t *second = el0_context_slot_space(1);
  check(first->writable.physical.start != second->writable.physical.start &&
        first->stack.physical.start != second->stack.physical.start, 0,
        "distinct private data and stack backing");
  for (unsigned int id=0;id<PROCESS_CAPACITY;id++)
    check(diagnostic_retire(id),id,"destroy mapped process");
  reuse_test();
  check(el0_diag_idle_ready(), 0, "final idle-root restoration");
  console_printf("Application mapping test: %s (%u checks, %u failures)\n",
                 failures ? "FAIL" : "PASS", checks, failures);
  console_puts("AP translation probes and PXN/UXN descriptor inspection; "
               "application execution/instruction fetch not tested.\n");
}
