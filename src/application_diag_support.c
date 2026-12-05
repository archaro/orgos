// SPDX-License-Identifier: MIT
#include "application_diag_support.h"
#include "console.h"
#include "string.h"

application_diag_state_t app_diag;
static unsigned char text_tail[EL0_APP_TEXT_TOP - EL0_APP_TEXT_VA -
                               EL0_APP_PAGE_SIZE];

void app_diag_begin(const char *name) {
  app_diag.name = name;
  app_diag.checks = app_diag.failures = 0;
  memset(app_diag.owned, 0, sizeof(app_diag.owned));
  mmu_get_info(&app_diag.initial_mmu);
}

void app_diag_check(bool ok, unsigned int id, const char *what) {
  app_diag.checks++;
  if (!ok) {
    app_diag.failures++;
    console_printf("Application %s FAIL: context %u, %s\n", app_diag.name,
        id, what);
  }
}

bool app_diag_zero(const void *memory, size_t size) {
  const unsigned char *p = memory;
  for (size_t i = 0; i < size; i++)
    if (p[i])
      return false;
  return true;
}

void app_diag_snapshot(void) {
  for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++) {
    el0_context_get_info(id, &app_diag.before[id].info);
    app_diag.before[id].has_frame = el0_context_get_frame(id,
        &app_diag.before[id].frame);
    memcpy(app_diag.before[id].stack, el0_stack_backing(id),
        EL0_APP_PAGE_SIZE);
    memcpy(app_diag.before[id].data, application_data_backing(id),
        EL0_APP_PAGE_SIZE);
  }
}

void app_diag_unchanged(unsigned int id) {
  el0_context_info_t info;
  exception_frame_t frame;
  app_diag_check(el0_context_get_info(id, &info) &&
      el0_diag_same_context(&info, &app_diag.before[id].info) &&
      el0_context_get_frame(id, &frame) == app_diag.before[id].has_frame &&
      (!app_diag.before[id].has_frame ||
       memcmp(&frame, &app_diag.before[id].frame, sizeof(frame)) == 0) &&
      memcmp(el0_stack_backing(id), app_diag.before[id].stack,
             EL0_APP_PAGE_SIZE) == 0 &&
      memcmp(application_data_backing(id), app_diag.before[id].data,
             EL0_APP_PAGE_SIZE) == 0, id, "snapshot and both pages unchanged");
}

void app_diag_idle(void) {
  mmu_info_t now;
  mmu_get_info(&now);
  app_diag_check(el0_diag_idle_ready() &&
        el0_diag_same_mappings(&now, &app_diag.initial_mmu), 0,
        "idle root and permanent higher-half regime restored");
}

bool app_diag_remember(unsigned int id, bool started) {
  el0_context_info_t info;
  bool ok = started && el0_context_get_info(id, &info) && info.instance;
  app_diag_check(ok, id, "admit test-owned instance");
  if (ok)
    app_diag.owned[id] = info.instance;
  return ok;
}

bool app_diag_reset(unsigned int id) {
  el0_context_info_t info;
  bool ok = app_diag.owned[id] && el0_context_get_info(id, &info) &&
      info.instance == app_diag.owned[id] && el0_context_reset(id);
  app_diag_check(ok, id, "reset only the test-owned instance");
  if (ok) {
    app_diag.owned[id] = 0;
    el0_context_get_info(id, &info);
    app_diag_check(info.state == EL0_CONTEXT_EMPTY && !info.instance &&
          info.workload == EL0_WORKLOAD_NONE && !info.physical_data &&
          !info.address_space_root &&
          info.completion_reason == EL0_COMPLETION_NONE && !info.exit_status,
          id, "reset clears workload and completion association");
  }
  return ok;
}

void app_diag_initialised(unsigned int id) {
  el0_context_info_t info;
  exception_frame_t frame;
  const application_image_t *a = &application_image;
  exception_frame_t expected = {.elr = a->entry,
      .sp = a->stack.end, .sp_el0 = a->stack.end};
  app_diag_check(el0_context_get_info(id, &info) &&
      info.state == EL0_CONTEXT_READY &&
      info.workload == EL0_WORKLOAD_APPLICATION &&
      info.instance == app_diag.owned[id] &&
      info.completion_reason == EL0_COMPLETION_NONE && !info.exit_status &&
      info.physical_stack == el0_stack_physical(id) &&
      info.physical_data == application_data_physical(id) &&
      info.address_space_root ==
          mmu_context_address_space(id)->root_physical &&
      el0_context_user_memory_ready(id), id, "READY identity/root/backing");
  app_diag_check(el0_context_get_frame(id, &frame) &&
        memcmp(&frame, &expected, sizeof(frame)) == 0,
        id, "trusted entry, stack top and zero registers/NZCV/LR");
  const unsigned char *data = application_data_backing(id);
  size_t offset = (size_t)(a->data_start - a->writable.start);
  bool matches = true;
  for (size_t i = 0; i < EL0_APP_PAGE_SIZE; i++) {
    unsigned char expected_byte = i >= offset && i - offset < a->data_size ?
        a->data_template[i - offset] : 0;
    matches &= data[i] == expected_byte;
  }
  app_diag_check(matches && app_diag_zero(el0_stack_backing(id),
      EL0_APP_PAGE_SIZE), id,
        "exact template, zero BSS/unused writable capacity/stack");
}

void app_diag_execution_snapshot(unsigned int id) {
  app_diag_snapshot();
  // Reuse the active slot's two snapshot pages for immutable-byte oracles.
  // The peer retains full private data/stack/frame/lifecycle snapshots.
  // The shared tail stores the other supported executable pages.
  memcpy(app_diag.before[id].stack, application_image.text.backing,
      EL0_APP_PAGE_SIZE);
  size_t size = application_image.text.mapping_end - application_image.text.start;
  app_diag_check(size >= EL0_APP_PAGE_SIZE && size <= EL0_APP_TEXT_TOP -
      EL0_APP_TEXT_VA, id, "bounded immutable executable extent");
  if (size > EL0_APP_PAGE_SIZE && size <= EL0_APP_TEXT_TOP - EL0_APP_TEXT_VA)
    memcpy(text_tail, application_image.text.backing + EL0_APP_PAGE_SIZE,
           size - EL0_APP_PAGE_SIZE);
  memcpy(app_diag.before[id].data, application_image.constants.backing,
         EL0_APP_PAGE_SIZE);
}

void app_diag_execution_environment(void) {
  mmu_info_t now;
  mmu_get_info(&now);
  if (!el0_diag_idle_ready() ||
      !el0_diag_same_mappings(&now, &app_diag.initial_mmu))
    exception_panic(4, 0, (uintptr_t)app_diag_execution_environment, 0, 5);
  app_diag_idle();
}

void app_diag_execution_preserved(unsigned int id) {
  app_diag_unchanged(1U - id);
  size_t size = application_image.text.mapping_end - application_image.text.start;
  app_diag_check(size >= EL0_APP_PAGE_SIZE && size <= EL0_APP_TEXT_TOP -
      EL0_APP_TEXT_VA && (size == EL0_APP_PAGE_SIZE ||
      memcmp(text_tail, application_image.text.backing + EL0_APP_PAGE_SIZE,
             size - EL0_APP_PAGE_SIZE) == 0) &&
      memcmp(app_diag.before[id].stack, application_image.text.backing,
               EL0_APP_PAGE_SIZE) == 0 &&
        memcmp(app_diag.before[id].data, application_image.constants.backing,
               EL0_APP_PAGE_SIZE) == 0, id, "immutable pages unchanged");
  app_diag_execution_environment();
}

bool app_diag_start(unsigned int id) {
  app_diag_execution_snapshot(id);
  bool ok = app_diag_remember(id, el0_context_start_application(id));
  app_diag_execution_preserved(id);
  if (!ok)
    return false;
  app_diag_initialised(id);
  el0_context_info_t info;
  app_diag_check(el0_context_get_info(id, &info) && !info.resumptions &&
      !info.yields &&
        !info.result && !info.kernel_failures && !info.entered_root &&
        !info.trapped_root && !info.restored_root, id,
        "fresh execution counters and observations");
  return true;
}
