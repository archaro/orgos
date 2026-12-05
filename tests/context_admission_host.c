// Synthetic host fixture: actual admission/policy/dispatch code, stubbed
// hardware and context transition. No AArch64 instructions execute here.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/el0_context.c"
#include "../src/ipc.h"
#include "../src/syscall.h"
#include "../src/user_memory.h"
#include "../src/el0_diag_support.h"
#ifdef TEST_EXIT
#include <setjmp.h>
static bool custom_call, expect_panic, break_completion;
static el0_syscall_request_t next_call;
static jmp_buf panic_return;
#endif

unsigned char diagnostic_page[4096] __attribute__((aligned(4096)));
__asm__(".global __el0_text_start, __el0_text_end\n"
        ".set __el0_text_start, diagnostic_page\n"
        ".set __el0_text_end, diagnostic_page+4096\n"
        ".global el0_context_program, el0_context_program_end\n"
        ".set el0_context_program, diagnostic_page\n"
        ".set el0_context_program_end, diagnostic_page+256\n"
        ".global el0_context_fault_program, el0_context_stack_fault_program\n"
        ".set el0_context_fault_program, diagnostic_page+32\n"
        ".set el0_context_stack_fault_program, diagnostic_page+64\n"
        ".global ipc_diag_trap\n"
        ".set ipc_diag_trap, diagnostic_page+768\n"
        ".global syscall_diag_exit_resume, ipc_client_exit_resume\n"
        ".set syscall_diag_exit_resume, diagnostic_page+512\n"
        ".set ipc_client_exit_resume, diagnostic_page+516\n");

static unsigned char stacks[2][4096], data_pages[2][4096], code[4096];
static const unsigned char template[] = {0x12, 0x34, 0x56};
static const unsigned char immutable[
#ifdef TEST_STARTUP
    4096
#endif
] = {
  0x61, 0, 0x73, 0x84, 0x95, 0xa6, 0xb7, 0xc8,
  0xd9, 0xea, 0xfb, 0x1c, 0x2d, 0x3e, 0x4f, 0x50
};
#ifndef TEST_GENERIC_IMAGE
const application_image_t application_image = {
  .entry = EL0_APP_TEXT_VA,
  .text = {.start = EL0_APP_TEXT_VA, .end = EL0_APP_TEXT_VA + 64,
    .mapping_end = EL0_APP_TEXT_VA + 4096, .capacity_end = EL0_APP_TEXT_TOP,
    .backing = code},
  .constants = {.start = EL0_APP_RODATA_VA,
    .end = EL0_APP_RODATA_VA + sizeof(immutable),
    .mapping_end = EL0_APP_RODATA_TOP, .capacity_end = EL0_APP_RODATA_TOP,
    .backing = immutable},
  .data_start = EL0_APP_DATA_VA + 16, .data_size = sizeof(template),
  .data_offset = 8192, .data_template = template, .payload_size = 8195,
  .bss = {EL0_APP_DATA_VA + 24, EL0_APP_DATA_VA + 32},
  .writable = {EL0_APP_DATA_VA, EL0_APP_DATA_TOP},
  .stack = {EL0_STACK_VA, EL0_STACK_TOP}
};
#endif
static mmu_address_space_t idle_space = {.root_physical = 0x1000};
static mmu_address_space_t spaces[2] = {
  {.root_physical = 0x2000, .state = MMU_SPACE_SEALED},
  {.root_physical = 0x3000, .state = MMU_SPACE_SEALED}
};
static paddr_t current_root = 0x1000;
static bool environment = true, serial_active, image_valid = true;
static bool bad_backing;
static uint64_t trap_esr = 0x56000000, trap_pc;
static bool bad_pa, bad_uxn, bad_pxn, bad_ap;

#ifndef TEST_GENERIC_IMAGE
bool application_image_valid(void) { return image_valid; }
#endif
bool mmu_enabled(void) { return environment; }
bool mmu_user_mappings_ready(void) { return environment; }
bool el0_test_active(void) { return serial_active; }
paddr_t mmu_current_root(void) { return current_root; }
const mmu_address_space_t *mmu_context_address_space(unsigned int id) {
  return id < 2 ? &spaces[id] : NULL;
}
const mmu_address_space_t *mmu_kernel_address_space(void) {
  return &idle_space;
}
void *el0_stack_backing(unsigned int id) { return id < 2 ? stacks[id] : NULL; }
void *application_data_backing(unsigned int id) {
  return id < 2 ? data_pages[id] : NULL;
}
paddr_t el0_stack_physical(unsigned int id) {
  return id < 2 ? 0x100000 + id * 4096 : UINT64_MAX;
}
paddr_t application_data_physical(unsigned int id) {
  return id < 2 && !bad_backing ? 0x102000 + id * 4096 : UINT64_MAX;
}
bool kernel_pointer_physical(const void *p, size_t size, paddr_t *pa) {
  const void *bases[] = {stacks[0], stacks[1], data_pages[0], data_pages[1],
                         code, template, immutable
#ifdef TEST_GENERIC_IMAGE
                         , __app_payload_start
#endif
  };
  const size_t lengths[] = {4096, 4096, 4096, 4096, 4096,
                            sizeof(template), sizeof(immutable)
#ifdef TEST_GENERIC_IMAGE
                            , PAYLOAD_SIZE
#endif
  };
  const paddr_t physical[] = {0x100000, 0x101000, 0x102000, 0x103000,
                              0x110000, 0x112000, 0x113000
#ifdef TEST_GENERIC_IMAGE
                              , 0x110000
#endif
  };
  for (unsigned int i = 0; i < sizeof(bases) / sizeof(bases[0]); i++) {
    uintptr_t offset = (uintptr_t)p - (uintptr_t)bases[i];
    if (offset < lengths[i] && size && size <= lengths[i] - offset) {
      *pa = physical[i] + offset;
      return true;
    }
  }
  return false;
}
bool mmu_space_inspect(const mmu_address_space_t *space, vaddr_t pc,
    mmu_descriptor_info_t *info) {
  if (!space)
    return false;
  *info = (mmu_descriptor_info_t){.kind = MMU_DESC_PAGE,
      .physical_address = pc >= EL0_APP_TEXT_VA && pc < EL0_APP_TEXT_TOP ?
          0x110000 + pc - EL0_APP_TEXT_VA : pc,
      .access_permissions = bad_ap ? 1 : 3, .pxn = !bad_pxn,
      .uxn = bad_uxn, .access_flag = true, .attr_index = MMU_ATTR_NORMAL_WB,
      .leaf_descriptor = 3ULL << 8};
  info->physical_address += bad_pa ? 4096 : 0;
  return true;
}
bool mmu_activate_address_space(const mmu_address_space_t *space) {
  if (!environment)
    return false;
  current_root = space->root_physical;
  ((mmu_address_space_t *)space)->state = MMU_SPACE_ACTIVE;
  return true;
}
bool mmu_restore_kernel_space(void) {
  current_root = idle_space.root_physical;
  spaces[0].state = spaces[1].state = MMU_SPACE_SEALED;
  return true;
}
bool el0_stack_probe(paddr_t backing, paddr_t peer, el0_stack_probe_t *probe) {
  (void)peer;
  *probe = (el0_stack_probe_t){.checked = true, .valid = true,
      .read_physical = backing, .write_physical = backing};
  return true;
}
void exception_panic(uint64_t a, uint64_t b, uint64_t c, uint64_t d,
    uint64_t e) {
  (void)a; (void)b; (void)c; (void)d; (void)e;
#ifdef TEST_EXIT
  if (expect_panic)
    longjmp(panic_return, 1);
#endif
  abort();
}
#ifndef TEST_REAL_IPC
bool ipc_call(unsigned int id, const uint64_t arguments[6], ipc_result_t *r) {
  (void)id; (void)arguments; (void)r;
#ifdef TEST_EXIT
  if (break_completion) {
    servicing = NULL; // Host-only invariant injection after begin.
    *r = (ipc_result_t){0};
    return true;
  }
#endif
  abort(); // The fixture executes only NOP dispatch.
}
#endif
uint64_t el0_context_switch(void) {
  exception_frame_t kernel = {.spsr = 0x3c5};
  exception_frame_t *user = el0_context_enter(&kernel);
#ifdef TEST_GENERIC_IMAGE
  assert(active->info.workload != EL0_WORKLOAD_APPLICATION);
#endif
  exception_frame_t event = *user;
  event.vector = 8;
  event.esr = trap_esr;
#ifdef TEST_STARTUP
  startup_transition(user, &event, (unsigned int)(active - contexts));
#else
  if (active->info.workload == EL0_WORKLOAD_APPLICATION &&
#ifdef TEST_EXIT
      !custom_call &&
#endif
      user->elr == application_image.entry + 8 && trap_esr == 0x56000000)
    event.esr = 0xf2000000; // Synthetic sentinel BRK on an explicit re-entry.
  event.elr = trap_pc ? trap_pc :
      active->info.workload == EL0_WORKLOAD_APPLICATION ?
      application_image.entry + 8 : user->elr + 4;
  if (active->info.workload == EL0_WORKLOAD_APPLICATION) {
    event.x[8] = SYSCALL_NOP;
    memset(event.x, 0, 6 * sizeof(event.x[0]));
#ifdef TEST_EXIT
    if (custom_call) {
      event.x[8] = next_call.operation;
      memcpy(event.x, next_call.arguments, sizeof(next_call.arguments));
    }
#endif
  }
#endif
  assert(active == &contexts[current_root == spaces[0].root_physical ? 0 : 1]);
  assert(el0_context_handle_exception(&event));
  return 0;
}

typedef struct {
  el0_slot_t slots[2];
  unsigned char stacks[2][4096], data[2][4096];
  uint64_t instance;
  el0_slot_t *active_slot, *service_owner;
  exception_frame_t *continuation;
} snapshot_t;
static snapshot_t saved;
static unsigned int checks;
static void capture(void) {
  memcpy(saved.slots, contexts, sizeof(contexts));
  memcpy(saved.stacks, stacks, sizeof(stacks));
  memcpy(saved.data, data_pages, sizeof(data_pages));
  saved.instance = last_instance;
  saved.active_slot = active;
  saved.service_owner = servicing;
  saved.continuation = kernel_return;
}
static void unchanged(void) {
  for (unsigned int id = 0; id < 2; id++) {
    assert(saved.slots[id].space == contexts[id].space);
    assert(saved.slots[id].image == contexts[id].image);
    assert(el0_diag_same_context(&saved.slots[id].info, &contexts[id].info));
    assert(!memcmp(&saved.slots[id].saved, &contexts[id].saved,
                   sizeof(exception_frame_t)));
  }
  assert(!memcmp(saved.stacks, stacks, sizeof(stacks)));
  assert(!memcmp(saved.data, data_pages, sizeof(data_pages)));
  assert(saved.instance == last_instance);
  assert(saved.active_slot == active && saved.service_owner == servicing &&
         saved.continuation == kernel_return);
  checks++;
}
static void initialised(unsigned int id) {
  exception_frame_t expected = {.elr = application_image.entry,
      .sp = EL0_STACK_TOP, .sp_el0 = EL0_STACK_TOP};
  assert(!memcmp(&contexts[id].saved, &expected, sizeof(expected)));
  for (unsigned int i = 0; i < 4096; i++) {
    assert(stacks[id][i] == 0);
    assert(data_pages[id][i] == (i >= 16 && i < 19 ? template[i - 16] : 0));
  }
  assert(contexts[id].image == &application_image);
  assert(contexts[id].info.workload == EL0_WORKLOAD_APPLICATION);
  assert(contexts[id].info.completion_reason == EL0_COMPLETION_NONE);
  assert(contexts[id].info.exit_status == 0);
  checks++;
}

int main(void) {
  for (unsigned int id = 0; id < 2; id++) {
    memset(stacks, 0xa5, sizeof(stacks));
    memset(data_pages, 0x5a, sizeof(data_pages));
    capture();
    assert(!el0_context_start_application(2));
    assert(!el0_context_start_application(UINT32_MAX));
    unchanged();
    environment = false;
    assert(!el0_context_start_application(id));
    environment = true;
    unchanged();
    serial_active = true;
    assert(!el0_context_start_application(id));
    serial_active = false;
    unchanged();
    current_root = spaces[id].root_physical;
    assert(!el0_context_start_application(id));
    current_root = idle_space.root_physical;
    unchanged();
    image_valid = false;
    assert(!el0_context_start_application(id));
    image_valid = true;
    unchanged();
    bad_backing = true;
    assert(!el0_context_start_application(id));
    bad_backing = false;
    unchanged();
    active = &contexts[id];
    assert(!el0_context_start_application(id));
    active = NULL;
    unchanged();
    exception_frame_t continuation = {0};
    kernel_return = &continuation;
    assert(!el0_context_start_application(id));
    kernel_return = NULL;
    unchanged();
    bool *invalid[] = {&bad_pa, &bad_uxn, &bad_pxn, &bad_ap};
    for (unsigned int n = 0; n < 4; n++) {
      *invalid[n] = true;
      assert(!el0_context_start_application(id));
      *invalid[n] = false;
      unchanged();
    }
    exception_frame_t diagnostic = {.elr = application_image.entry,
        .sp = EL0_STACK_TOP, .sp_el0 = EL0_STACK_TOP};
    assert(!el0_context_start(id, &diagnostic));
    assert(!el0_context_start(id, NULL));
    unchanged();
    uint64_t counter = last_instance;
    last_instance = UINT64_MAX;
    capture();
    assert(!el0_context_start_application(id));
    unchanged();
    last_instance = counter;
    assert(el0_context_start_application(id));
    initialised(id);
    assert(contexts[id].info.instance == counter + 1);
    capture();
    assert(!el0_context_start_application(id));
    assert(!el0_context_start(id, &diagnostic));
    unchanged();
    contexts[id].image = NULL;
    capture();
    assert(!el0_context_user_memory_ready(id));
    assert(!el0_context_resume(id));
    unchanged();
    contexts[id].image = &application_image;
    paddr_t owned_data = contexts[id].info.physical_data;
    contexts[id].info.physical_data++;
    capture();
    assert(!el0_context_user_memory_ready(id));
    assert(!el0_context_resume(id));
    unchanged();
    contexts[id].info.physical_data = owned_data;
    unsigned char byte;
    assert(user_memory_copy_from(id, &byte, EL0_STACK_VA, 1) && byte == 0);
    assert(user_memory_validate(id, EL0_APP_DATA_VA, 1, USER_MEMORY_READ));
    assert(syscall_resume(id));
    assert(contexts[id].info.state == EL0_CONTEXT_YIELDED);
    assert(!contexts[id].saved.x[0] && !contexts[id].saved.x[1]);
    assert(contexts[id].image == &application_image);
    assert(el0_context_reset(id));
    assert(contexts[id].info.workload == EL0_WORKLOAD_NONE);
    assert(!contexts[id].image);
    assert(el0_context_start_application(id));
    assert(el0_context_resume(id));
    el0_syscall_request_t request;
    assert(el0_context_syscall_begin(id, &request));
    capture();
    assert(!el0_context_start_application(id));
    assert(!el0_context_start_application(1 - id));
    assert(!el0_context_reset(id));
    unchanged();
    assert(el0_context_syscall_complete(id, 0, 0));
    assert(el0_context_reset(id));
    // Synthetic cross-region branch/trap: identical legacy PC and ESR,
    // actual production exception handler, different admission identities.
    assert(el0_context_start_application(id));
    trap_esr = 0x56000040;
    trap_pc = (uintptr_t)__el0_text_start + 4;
    assert(el0_context_resume(id));
    assert(contexts[id].info.state == EL0_CONTEXT_FAULTED);
    capture();
    assert(!el0_context_start_application(id));
    unchanged();
    assert(el0_context_reset(id));
    diagnostic.elr = (uintptr_t)__el0_text_start;
    assert(el0_context_start(id, &diagnostic));
    assert(el0_context_resume(id));
    assert(contexts[id].info.state == EL0_CONTEXT_YIELDED);
    assert(contexts[id].info.workload == EL0_WORKLOAD_DIAGNOSTIC);
    assert(!contexts[id].image);
    assert(el0_context_reset(id));
    assert(el0_context_start(id, &diagnostic));
    trap_esr = 0x56000041;
    assert(el0_context_resume(id));
    assert(contexts[id].info.state == EL0_CONTEXT_EXITED);
    uint64_t exited_instance = contexts[id].info.instance;
    assert(el0_context_start_application(id));
    initialised(id);
    assert(contexts[id].info.instance == exited_instance + 1);
    assert(el0_context_reset(id));
    trap_esr = 0x56000000; trap_pc = 0;
    // Old frame aliases survive the commit-time scrub through a local copy.
    memcpy(stacks[id], &diagnostic, sizeof(diagnostic));
    assert(el0_context_start(id, (exception_frame_t *)stacks[id]));
    assert(!memcmp(&contexts[id].saved, &diagnostic, sizeof(diagnostic)));
    assert(el0_context_reset(id));
  }
  paddr_t pa;
  assert(kernel_user_instruction_valid(&spaces[0], EL0_APP_TEXT_VA, &pa));
  assert(!kernel_user_instruction_valid(&spaces[0],
      EL0_APP_TEXT_VA + 64, &pa));
  assert(!kernel_user_instruction_valid(&spaces[0],
      EL0_APP_TEXT_TOP - 4, &pa));
  assert(!kernel_user_instruction_valid(&spaces[0], EL0_APP_TEXT_VA + 1, &pa));
  printf("PASS: %u transactional checks; both IDs, synthetic traps/dispatch, "
         "workload policy, ownership, padding and reuse\n", checks);
  return 0;
}
