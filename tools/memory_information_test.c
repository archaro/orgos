#include "process_reference_model.h"
// Focused production service/client/EL0 presentation check. Caller, FDT and
// MMU observations are modeled; page accounting uses the real allocator.
// No hardware IPC or AArch64 execution is claimed by this native fixture.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <orgos/memory.h>
#include <orgos/ipc.h>
#include <orgos/syscall.h>
#include "ipc_internal.h"
#include "memory_information.h"
#include "application_authority.h"
#include "startup_observations.h"
#include "physmem.h"
#include "page.h"
#include "user_space_factory.h"
#include "el0_context.h"
#include "../userspace/applications/console/memory_commands.h"

static fdt_memory_map_t firmware;
static physmem_map_t physical, saved_physical;
static bool available = true, accounting_available=true;
static user_space_accounting_t modeled_accounting={.metadata_bytes=16384};
bool user_space_get_accounting(user_space_accounting_t *out) {
  *out=(user_space_accounting_t){.metadata_bytes=16384};
  if (!available || !accounting_available) return false;
  *out=modeled_accounting;return true;
}
static unsigned int parses, calls, sender;
static int claim_id = -1, corrupt = -1;
static unsigned char corruption;
static bool forced;
static orgos_ipc_result_t forced_result;
static el0_context_info_t contexts[PROCESS_CAPACITY];
static char output[65536];
static size_t used, output_limit;
uint64_t timer_now_us(void) { return 0; }
static bool output_failed;
bool fdt_get_memory_map(fdt_memory_map_t *map) {
  parses++;
  if (!available) return false;
  *map = firmware;
  return true;
}
const physmem_map_t *physmem_get_map(void) { return available ? &physical : NULL; }
uint64_t mmu_ram_mapped_bytes(void) { return available ? 0x12345000 : 0; }
bool el0_context_get_info(unsigned int id, el0_context_info_t *info) {
  if (id >= PROCESS_CAPACITY || !info) return false;
  *info = contexts[id]; return true;
}
bool el0_context_instance_live(unsigned int id, uint64_t instance) {
  return id < PROCESS_CAPACITY && instance && contexts[id].instance == instance &&
      contexts[id].lifetime == EL0_INSTANCE_LIVE;
}
bool el0_context_foreground_quiescent(void) { return claim_id < 0; }
bool el0_context_user_memory_ready(unsigned int id) { return id < PROCESS_CAPACITY; }
bool el0_context_syscall_owned(unsigned int id) { return claim_id == (int)id; }

// Any accidental live mailbox dependency fails the fixture immediately.
bool mailbox_get_board_revision(uint32_t *v) { (void)v; abort(); }
bool mailbox_get_clock_rate(uint32_t id, uint32_t *v) { (void)id; (void)v; abort(); }
bool mailbox_get_arm_memory(uint32_t *b, uint32_t *s) { (void)b; (void)s; abort(); }

static ipc_result_t raw(unsigned int id, uint64_t op, const unsigned char *request,
    size_t length, unsigned char *reply, size_t capacity) {
  claim_id = id;
  contexts[id].state = EL0_CONTEXT_SYSCALL;
  ipc_result_t result = ipc_memory(id, op, request, length, reply, capacity);
  contexts[id].state = EL0_CONTEXT_YIELDED;
  claim_id = -1;
  return result;
}

orgos_ipc_result_t orgos_ipc_call(uint64_t endpoint, uint64_t operation,
    const void *request, size_t length, void *reply, size_t capacity) {
  assert(!output_failed); // No service request may follow output failure.
  assert(endpoint == IPC_ENDPOINT_MEMORY);
  calls++;
  if (forced) return forced_result;
  if (length) {
    assert(request && length == 8);
    const unsigned char *bytes = request;
    assert(!bytes[4] && !bytes[5] && !bytes[6] && !bytes[7]);
  }
  memset(reply, 0xd7, capacity);
  ipc_result_t result = raw(sender, operation, request, length, reply, capacity);
  if (!result.status && corrupt >= 0) {
    assert((size_t)corrupt < result.length);
    ((unsigned char *)reply)[corrupt] = corruption;
  }
  return (orgos_ipc_result_t){result.status, result.length};
}

static bool emit(const char *text, size_t length) {
  assert(!output_failed);
  for (size_t i = 0; i < length; i++) {
    if (used == output_limit) { output_failed = true; return false; }
    assert(used + 1 < sizeof(output));
    output[used++] = text[i];
  }
  output[used] = 0;
  return true;
}
typedef console_command_result_t (*handler_t)(const char *,
    console_command_output_t);
static console_command_result_t command(handler_t handler, const char *args,
    size_t limit) {
  used = 0; output[0] = 0; output_limit = limit; output_failed = false;
  return handler(args, emit);
}
static void rejected(uint64_t operation, const unsigned char *request,
    size_t length, size_t capacity, int64_t status) {
  unsigned char reply[256], before[256];
  memset(reply, 0xa7, sizeof(reply)); memcpy(before, reply, sizeof(reply));
  ipc_result_t result = raw(sender, operation, request, length, reply, capacity);
  assert(result.status == status && !result.length);
  assert(!memcmp(reply, before, sizeof(reply)));
}

typedef orgos_memory_record_result_t (*getter_t)(uint32_t);
static const getter_t getters[] = {orgos_memory_get_fdt_bank,
  orgos_memory_get_fdt_reservation, orgos_memory_get_physical_bank,
  orgos_memory_get_physical_reservation};

static void protocol(void) {
  unsigned char request[9] = {0};
  for (uint64_t op = 0; op < 6; op++) {
    size_t length = op < 2 ? 0 : 8;
    size_t capacity = op == 0 ? IPC_MEMORY_SUMMARY_SIZE : op == 1 ? 16 : 32;
    rejected(op, request, length + 1, capacity, SYSCALL_EINVAL);
    if (length) rejected(op, request, length - 1, capacity, SYSCALL_EINVAL);
    rejected(op, request, length, capacity - 1, SYSCALL_ENOBUFS);
    if (op >= 2) {
      request[4] = 1; rejected(op, request, length, capacity, SYSCALL_EINVAL);
      request[4] = 0; request[3] = 0xff;
      rejected(op, request, length, capacity, SYSCALL_EINVAL); request[3] = 0;
    }
  }
  rejected(6, NULL, 0, IPC_MEMORY_SUMMARY_SIZE, SYSCALL_ENOSYS);
  rejected(UINT64_MAX, NULL, 0, IPC_MEMORY_SUMMARY_SIZE, SYSCALL_ENOSYS);
  rejected(1ULL << 32, NULL, 0, IPC_MEMORY_SUMMARY_SIZE, SYSCALL_ENOSYS);
  sender = 1;
  orgos_memory_summary_result_t public = orgos_memory_get_summary();
  assert(!public.call.status && !public.call.bad_reply);
  for (uint64_t op = 1; op < 6; op++)
    rejected(op, NULL, 0, 0, SYSCALL_EACCES);
  sender = 0;
  contexts[0].workload = EL0_WORKLOAD_DIAGNOSTIC;
  rejected(0, NULL, 0, IPC_MEMORY_SUMMARY_SIZE, SYSCALL_EACCES);
  contexts[0].workload = EL0_WORKLOAD_APPLICATION;
}

static void malformed(void) {
  forced = true;
  const orgos_ipc_result_t failures[] = {{0, IPC_MEMORY_SUMMARY_SIZE-1}, {0, IPC_MEMORY_SUMMARY_SIZE+1}, {1, 0},
    {SYSCALL_EFAULT, 1}, {SYSCALL_ENOBUFS - 1, 0}};
  for (unsigned int i = 0; i < sizeof(failures)/sizeof(failures[0]); i++) {
    forced_result = failures[i];
    orgos_memory_summary_result_t r = orgos_memory_get_summary();
    assert(r.call.bad_reply && r.call.status == SYSCALL_EINVAL && !r.info.page_size);
  }
  forced_result = (orgos_ipc_result_t){SYSCALL_ENOENT, 0};
  orgos_memory_summary_result_t error = orgos_memory_get_summary();
  assert(error.call.status == SYSCALL_ENOENT && !error.call.bad_reply);
  forced = false;
  const unsigned int offsets[] = {0,1,2,3,4,5,6,7,88,89,90,91,92,93,94,95,136,137,143};
  for (unsigned int i = 0; i < sizeof(offsets)/sizeof(offsets[0]); i++) {
    corrupt = offsets[i]; corruption = 2;
    assert(orgos_memory_get_summary().call.bad_reply);
  }
  corrupt=168;corruption=1;assert(orgos_memory_get_summary().call.bad_reply);
  corrupt=176;corruption=1;assert(orgos_memory_get_summary().call.bad_reply);
  corrupt=151;corruption=0xff;assert(orgos_memory_get_summary().call.bad_reply);
  corrupt = 48; corruption = 1; assert(orgos_memory_get_summary().call.bad_reply);
  corrupt = 20; corruption = 3; assert(orgos_memory_get_summary().call.bad_reply);
  corrupt = 96; corruption = 255; assert(orgos_memory_get_summary().call.bad_reply);
  corrupt = 1; corruption = 255;
  assert(orgos_memory_get_startup_address().call.bad_reply);
  for (unsigned int g = 0; g < 4; g++) {
    corrupt = 0; corruption = 9; assert(getters[g](0).call.bad_reply);
    corrupt = 4; corruption = 1; assert(getters[g](0).call.bad_reply);
    corrupt = 12; corruption = 1; assert(getters[g](0).call.bad_reply);
    corrupt = 8; corruption = 99; assert(getters[g](0).call.bad_reply);
    uint32_t end = !available ? 0 : g == 0 || g == 2 ? 16 : g == 1 ? 64 : 67;
    corrupt = 16; corruption = 1; assert(getters[g](end).call.bad_reply);
    corrupt = 24; corruption = 1; assert(getters[g](end).call.bad_reply);
  }
  corrupt = -1;
}

static void inventories(void) {
  const uint32_t counts[] = {physical.bank_count, firmware.reservation_count,
    physical.bank_count, physical.reservation_count};
  for (unsigned int g = 0; g < 4; g++) {
    for (uint32_t i = 0; i <= counts[g]; i++) {
      orgos_memory_record_result_t r = getters[g](i);
      assert(!r.call.status && !r.call.bad_reply);
      assert(r.record.index == i);
      assert(r.record.state == (!available ? IPC_MEMORY_RECORD_UNAVAILABLE :
          i == counts[g] ? IPC_MEMORY_RECORD_END : IPC_MEMORY_RECORD_PRESENT));
      if (!available || i == counts[g]) continue;
      uint64_t base = g == 0 ? firmware.banks[i].address : g == 1 ?
          firmware.reservations[i].range.address : g == 2 ? physical.banks[i].address :
          physical.reservations[i].address;
      uint64_t size = g == 0 ? firmware.banks[i].size : g == 1 ?
          firmware.reservations[i].range.size : g == 2 ? physical.banks[i].size :
          physical.reservations[i].size;
      assert(r.record.base == base && r.record.size == size);
      uint32_t kind = g == 0 || g == 2 ? 0 : i < 64 ?
          (i % 2 ? 2U : 1U) : i == 64 ? 3U : i == 65 ? 4U : 5U;
      assert(r.record.kind == kind);
    }
    if (available) {
      orgos_memory_record_result_t r = getters[g](counts[g] + 1);
      assert(r.call.status == SYSCALL_EINVAL && !r.call.bad_reply);
    }
  }
}

static void presentation(void) {
  const struct { handler_t handler; const char *args; } commands[] = {
    {console_memory, ""}, {console_fdt_memory, "memory"},
    {console_physmem, ""}, {console_page, ""}
  };
  for (unsigned int i = 0; i < 4; i++) {
    assert(command(commands[i].handler, commands[i].args,
        sizeof(output) - 1) == COMMAND_CONTINUE);
    size_t length = used;
    for (size_t n = 0; n < length; n += 37) {
      assert(command(commands[i].handler, commands[i].args, n) ==
          COMMAND_OUTPUT_ERROR);
      assert(output_failed && used == n);
    }
  }
  const struct { handler_t handler; const char *args; } invalid[] = {
    {console_memory, "x"}, {console_fdt_memory, "bogus"},
    {console_fdt_memory, "memory x"}, {console_physmem, "x"},
    {console_page, "test"}
  };
  for (unsigned int i = 0; i < 5; i++) {
    unsigned int before = calls;
    assert(command(invalid[i].handler, invalid[i].args, sizeof(output)-1) ==
        COMMAND_CONTINUE);
    assert(calls == before && strstr(output, "Usage:"));
  }
  sender = 1;
  assert(command(console_memory, "", sizeof(output)-1) == COMMAND_CONTINUE);
  assert(strstr(output, "restricted") && !strstr(output, "Startup ARM base/end"));
  unsigned int before = calls;
  assert(command(console_fdt_memory, "memory", sizeof(output)-1) ==
      COMMAND_CONTINUE);
  assert(strstr(output, "restricted") || !available);
  assert(calls - before == (available ? 2U : 1U));
  sender = 0;
}

int main(int argc, char **argv) {
  available = argc < 2 || strcmp(argv[1], "unavailable");
  bool old = argc > 1 && !strcmp(argv[1], "old");
  uint32_t revision = old ? 2 : 0xc03111;
  startup_observations_record(available, revision, available, old ? 0 : 0x34560000,
      0x30000000, available, 54000000, available ? 54000000 : 48000000);
  startup_observations_t boot = *startup_observations_get();
  startup_observations_record(false, 0, false, 0, 0, false, 0, 0);
  assert(!memcmp(&boot, startup_observations_get(), sizeof(boot)));
  firmware.address_cells = firmware.size_cells = 2;
  firmware.bank_count = physical.bank_count = 16;
  for (unsigned int i = 0; i < 16; i++) {
    firmware.banks[i] = (fdt_memory_range_t){i == 15 ? 0x100000000ULL :
      0x100000 + i * 0x10000, 8 * PAGE_SIZE};
    physical.banks[i] = firmware.banks[i];
    physical.described_ram_bytes += firmware.banks[i].size;
  }
  firmware.reservation_count = 64; physical.reservation_count = 67;
  for (unsigned int i = 0; i < 64; i++) {
    uint64_t base = i < 2 ? 0x100000 + i * PAGE_SIZE :
        0x800000000ULL + i * PAGE_SIZE;
    firmware.reservations[i] = (fdt_reservation_t){
      {base, 2 * PAGE_SIZE}, i % 2 ? FDT_RESERVE_NODE : FDT_RESERVE_HEADER};
    physical.reservations[i] = (physmem_reservation_t){base, 2 * PAGE_SIZE,
      i % 2 ? PHYSMEM_RESERVED_FDT_NODE : PHYSMEM_RESERVED_FDT_HEADER};
  }
  physical.reservations[64] = (physmem_reservation_t){0x200000, PAGE_SIZE, PHYSMEM_RESERVED_KERNEL};
  physical.reservations[65] = (physmem_reservation_t){0x102000, PAGE_SIZE, PHYSMEM_RESERVED_FDT_ORIGINAL};
  physical.reservations[66] = (physmem_reservation_t){0, PAGE_SIZE, PHYSMEM_RESERVED_LOW_PAGE};
  saved_physical = physical;
  memory_information_init(); memory_information_init();
  assert(parses == 1);
  if (available) assert(page_init(&physical));
  for (unsigned int id = 0; id < PROCESS_CAPACITY; id++)
    contexts[id] = (el0_context_info_t){.instance = id + 1,
      .state = EL0_CONTEXT_READY, .lifetime = EL0_INSTANCE_LIVE,
      .workload = EL0_WORKLOAD_APPLICATION};
  assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(0)));
  orgos_memory_summary_result_t s = orgos_memory_get_summary();
  assert(!s.call.status && !s.call.bad_reply);
  assert(s.info.board_valid == available && s.info.arm_valid == available &&
      s.info.installed_valid == (available && !old) &&
      s.info.uart_source == (available ? IPC_MEMORY_UART_FIRMWARE : IPC_MEMORY_UART_FALLBACK));
  if (available) {
    assert(s.info.total_pages == 128 && s.info.reserved_pages == 3 &&
        s.info.allocated_pages == 0 && s.info.free_pages == 125);
    assert(s.info.mapped_bytes == 0x12345000);
    paddr_t page;
    assert(page_alloc(&page));
    s = orgos_memory_get_summary();
    assert(s.info.allocated_pages == 1 && s.info.free_pages == 124 && s.info.reserved_pages == 3);
    assert(page_free(page));
    paddr_t allocated[40];
    for (unsigned int n=0;n<40;n++) assert(page_alloc(&allocated[n]));
    modeled_accounting=(user_space_accounting_t){.metadata_bytes=16384,.pages=40,
        .live_pages=10,.retained_pages=10,.quarantined_pages=10,.unadmitted_pages=10};
    s=orgos_memory_get_summary();
    assert(!s.call.bad_reply && s.info.user_accounting_valid && s.info.user_pages==40 &&
        s.info.live_process_pages==10 && s.info.retained_process_pages==10 &&
        s.info.quarantined_user_pages==10 && s.info.unadmitted_user_pages==10);
    corrupt=168;corruption=41;assert(orgos_memory_get_summary().call.bad_reply);
    corrupt=192;corruption=11;assert(orgos_memory_get_summary().call.bad_reply);
    corrupt=136;corruption=0;assert(orgos_memory_get_summary().call.bad_reply);corrupt=-1;
    accounting_available=false;s=orgos_memory_get_summary();
    assert(!s.call.bad_reply && !s.info.user_accounting_valid && !s.info.user_pages);
    accounting_available=true;modeled_accounting=(user_space_accounting_t){.metadata_bytes=16384};
    for (unsigned int n=0;n<40;n++) assert(page_free(allocated[n]));
  }
  inventories(); protocol(); presentation();
  // Malformed decoder fixtures, independent of valid observation availability.
  output_failed = false;
  malformed();
  corrupt = -1;
  assert(parses == 1 && !memcmp(&physical, &saved_physical, sizeof(physical)));
  if (argc == 1) {
    assert(command(console_memory, "", sizeof(output)-1) == COMMAND_CONTINUE);
    puts("Native rendering of EL0 command handlers (not target execution):");
    fputs(output, stdout);
  }
  puts("Memory information: service/client/commands/accounting/protection PASS");
  return 0;
}
