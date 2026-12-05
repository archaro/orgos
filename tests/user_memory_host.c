// Reuse the synthetic hardware fixture, with real controlled copies and IPC.
// No production test hooks, user-frame edits or AArch64 execution.
#include "context_fixture.h"
#include "../src/ipc_internal.h"
#include "../src/ipc_abi.h"
#include <stdarg.h>

void console_printf(const char *format, ...) {
  va_list args;
  va_start(args, format);
  vfprintf(stderr, format, args);
  va_end(args);
  abort(); // Production IPC would report a trusted invariant violation.
}

void mmu_get_info(mmu_info_t *info) {
  *info = (mmu_info_t){.ttbr0 = current_root, .ttbr1 = 0x4000,
      .tcr = MMU_TCR_DUAL_4K, .mair = MMU_MAIR_DEVICE_NC_WB};
}
bool mmu_kernel_valid(void) { return environment; }

// Exercise the target application's copy-test helpers too, with synthetic
// hardware. Retain their static scope without adding production test APIs.
#define checks memory_checks
#define unchanged memory_unchanged
#include "../src/console_user_memory.c"
#undef unchanged
#undef checks

static unsigned int copies, transfers;
static unsigned char buffer[8192];

static void rejected(unsigned int id, vaddr_t address, size_t size,
    bool write_only) {
  fixture_capture();
  paddr_t original_root = mmu_current_root();
  memset(buffer, 0xa7, sizeof(buffer));
  assert(!user_memory_validate(id, address, size, USER_MEMORY_WRITE));
  assert(!user_memory_copy_to(id, address, buffer, size));
  if (!write_only) {
    assert(!user_memory_validate(id, address, size, USER_MEMORY_READ));
    assert(!user_memory_copy_from(id, buffer, address, size));
  }
  for (size_t i = 0; i < sizeof(buffer); i++)
    assert(buffer[i] == 0xa7);
  fixture_unchanged();
  assert(mmu_current_root() == original_root);
  copies++;
}

static void admitted(unsigned int id) {
  assert(el0_context_start_application(id));
  const application_image_t *a = &application_image;
  assert(user_memory_copy_from(id, buffer, a->data_start, a->data_size));
  assert(!memcmp(buffer, template, sizeof(template)));
  for (unsigned int i = 0; i < 4096; i++)
    buffer[i] = (unsigned char)(id * 71 + i * 13);
  assert(user_memory_copy_to(id, a->writable.start, buffer, 4096));
  assert(!memcmp(buffer, data_pages[id], 4096));
  for (unsigned int n = 0; n < 2; n++) {
    unsigned int offset = n ? 4095 : 0;
    unsigned char byte = buffer[offset];
    assert(user_memory_copy_to(id, a->writable.start + offset, &byte, 1));
    byte = 0;
    assert(user_memory_copy_from(id, &byte, a->writable.start + offset, 1));
    assert(byte == buffer[offset]);
  }
  assert(user_memory_copy_from(id, buffer, a->writable.end - 13, 13));
  assert(!memcmp(buffer, data_pages[id] + 4096 - 13, 13));
  assert(user_memory_copy_from(id, buffer, a->constants.start,
                               sizeof(immutable)));
  assert(!memcmp(buffer, immutable, sizeof(immutable)));
  assert(user_memory_copy_from(id, buffer, a->constants.end - 1, 1));
  assert(buffer[0] == immutable[sizeof(immutable) - 1]);
  copies++;
}

static unsigned int handler_calls;
static ipc_result_t failing(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity) {
  (void)sender; (void)operation; (void)request; (void)length;
  handler_calls++;
  memset(reply, 0xdc, capacity);
  return (ipc_result_t){SYSCALL_EINVAL, 0};
}

static void ipc_case(unsigned int id, vaddr_t request, size_t size,
    vaddr_t reply, size_t capacity, int64_t status, bool fail) {
  uint64_t args[] = {IPC_ENDPOINT_ECHO, IPC_ECHO, request, size, reply, capacity};
  ipc_outcome_t outcome;
  const ipc_endpoint_t fixture[] = {{IPC_ENDPOINT_ECHO, 3, failing}};
  unsigned char staged[IPC_MAX_REQUEST];
  bool source_valid = size <= sizeof(staged) && size &&
      user_memory_copy_from(id, staged, request, size);
  fixture_capture();
  handler_calls = 0;
  assert(ipc_transfer(id, args, fail ? fixture : ipc_endpoints,
                     fail ? 1 : ipc_endpoint_count, &outcome));
  assert(outcome.invariant == IPC_INVARIANT_NONE);
  assert(outcome.result.status == status);
  assert(outcome.invocations == (status == SYSCALL_EFAULT ? 0U : 1U));
  if (status == SYSCALL_OK) {
    assert(source_valid);
    unsigned char *expected = reply >= EL0_APP_DATA_VA ? fixture_saved.data[id] +
        (reply - EL0_APP_DATA_VA) : fixture_saved.stacks[id] + (reply - EL0_STACK_VA);
    memcpy(expected, staged, size);
    assert(outcome.result.length == size);
  } else {
    assert(outcome.result.length == 0);
  }
  if (fail)
    assert(handler_calls == 1);
  fixture_unchanged(); // Includes every caller/peer byte, frame, image and lifecycle.
  transfers++;
}

int main(void) {
  // Admission assertions run independently in context_admission_test.py.
  for (unsigned int id = 0; id < 2; id++) {
    admitted(id);
    admitted(1 - id);
    const application_image_t *a = &application_image;
    rejected(id, a->constants.start, 1, true);
    const struct { vaddr_t va; size_t size; } cases[] = {
      {a->text.start, 1}, {(uintptr_t)__el0_text_start, 1},
      {a->constants.end - 1, 2}, {a->constants.end, 1},
      {EL0_APP_RODATA_TOP - 1, 1}, {EL0_APP_TEXT_TOP - 4, 4},
      {a->constants.start, 4097}, {a->writable.end - 1, 2},
      {EL0_STACK_TOP - 1, 2}, {EL0_STACK_VA - 1, 2},
      {EL0_STACK_GUARD_VA, 1}, {EL0_STACK_TOP, 1},
      {el0_stack_physical(id), 1}, {application_data_physical(1 - id), 1},
      {(uintptr_t)template, 1}, {0xffffff8000000000ULL, 1},
      {0xfe000000, 1}, {0x600000000ULL, 1}, {UINT64_MAX - 3, 8},
      {a->writable.start, 0}
    };
    for (unsigned int n = 0; n < sizeof(cases) / sizeof(cases[0]); n++)
      rejected(id, cases[n].va, cases[n].size, false);
    rejected(2, a->writable.start, 1, false);
    assert(!user_memory_validate(id, a->writable.start, SIZE_MAX,
                                USER_MEMORY_READ));
    assert(!user_memory_validate(id, a->writable.start, 1,
                                (user_memory_access_t)2));
    bool *guards[] = {&environment, &serial_active, &image_valid};
    for (unsigned int n = 0; n < 3; n++) {
      bool original = *guards[n];
      *guards[n] = !original;
      rejected(id, a->writable.start, 1, false);
      rejected(id, a->constants.start, 1, false);
      *guards[n] = original;
    }
    current_root = spaces[id].root_physical;
    rejected(id, a->writable.start, 1, false);
    current_root = idle_space.root_physical;
    paddr_t original_data = contexts[id].info.physical_data;
    contexts[id].info.physical_data++;
    rejected(id, a->writable.start, 1, false);
    rejected(id, a->constants.start, 1, false);
    contexts[id].info.physical_data = original_data;
    active = &contexts[id]; // Synthetic transition blocks peer access too.
    rejected(id, a->writable.start, 1, false);
    rejected(1 - id, a->constants.start, 1, false);
    active = NULL;
    el0_workload_t workload = contexts[id].info.workload;
    contexts[id].info.workload = EL0_WORKLOAD_NONE;
    rejected(id, a->writable.start, 1, false);
    contexts[id].info.workload = workload;
    const el0_context_state_t states[] = {EL0_CONTEXT_EMPTY,
        EL0_CONTEXT_RUNNING, EL0_CONTEXT_EXITED, EL0_CONTEXT_FAULTED};
    for (unsigned int n = 0; n < 4; n++) {
      contexts[id].info.state = states[n]; // Host-only synthetic guard input.
      rejected(id, a->writable.start, 1, false);
      rejected(id, a->constants.start, 1, false);
    }
    contexts[id].info.state = EL0_CONTEXT_READY;
    assert(el0_context_reset(id)); // Fresh stack before mock execution.
    assert(el0_context_start_application(id));
    assert(el0_context_resume(id));
    el0_syscall_request_t call;
    assert(el0_context_syscall_begin(id, &call));
    assert(call.operation == SYSCALL_NOP);
    memset(data_pages[id], 0x8c, 4096);
    ipc_case(id, a->constants.start, sizeof(immutable), a->writable.start,
             32, 0, false);
    ipc_case(id, a->writable.start, 13, EL0_STACK_VA, 32, 0, false);
    ipc_case(id, a->writable.start, 37, a->writable.start + 5, 64, 0, false);
    ipc_case(id, a->writable.start + 5, 37, a->writable.start, 64, 0, false);
    ipc_case(id, a->writable.start, 13, a->writable.start + 128, 32,
             SYSCALL_EINVAL, true);
    ipc_case(id, a->writable.start, 1, a->constants.start, 1,
             SYSCALL_EFAULT, false);
    ipc_case(id, a->text.start, 1, a->writable.start, 1,
             SYSCALL_EFAULT, false);
    ipc_case(id, a->constants.end - 1, 2, a->writable.start, 2,
             SYSCALL_EFAULT, false);
    ipc_case(id, a->writable.end - 1, 2, a->writable.start, 2,
             SYSCALL_EFAULT, false);
    ipc_case(id, a->writable.start, 1, a->writable.end - 1, 2,
             SYSCALL_EFAULT, false);
    ipc_case(id, a->writable.start, 1, EL0_STACK_TOP - 1, 2,
             SYSCALL_EFAULT, false);
    ipc_case(id, application_data_physical(id), 1, a->writable.start, 1,
             SYSCALL_EFAULT, false);
    assert(el0_context_syscall_complete(id, 0, 0));
    assert(user_memory_copy_from(id, buffer, a->writable.start, 1));
    assert(el0_context_reset(id));
    exception_frame_t diagnostic = {.elr = (uintptr_t)__el0_text_start,
        .sp = EL0_STACK_TOP, .sp_el0 = EL0_STACK_TOP};
    assert(el0_context_start(id, &diagnostic));
    rejected(id, a->constants.start, 1, false);
    rejected(id, a->writable.start, 1, false);
    assert(user_memory_copy_from(id, buffer, EL0_STACK_VA, 1));
    assert(el0_context_reset(id));
    assert(el0_context_start_application(id));
    fixture_initialised(id);
    assert(el0_context_reset(id));
    assert(el0_context_reset(1 - id));
  }
  printf("PASS: %u copy groups, %u IPC cases; both IDs, const boundaries, "
         "all-or-nothing, lifecycle, staging and peer isolation\n",
         copies, transfers);
  mmu_get_info(&saved_mmu);
  application_tests();
  assert(failures == 0);
  assert(reset_all());
  printf("PASS: %u target application-copy diagnostic checks under "
         "synthetic hardware\n", memory_checks);
  extern void run_application_ipc_diagnostics(void);
  run_application_ipc_diagnostics();
}
