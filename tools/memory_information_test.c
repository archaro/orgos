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
#include <orgos/time.h>
#include <orgos/usb.h>
#include "ipc_internal.h"
#include "memory_information.h"
#include "memory_observation_authority.h"
#include "startup_observations.h"
#include "physmem.h"
#include "page.h"
#include "el0_context.h"
#include "../userspace/applications/console/commands.h"
#include "console_session.h"
#include "console_commands.h"
#include "terminal.h"

static fdt_memory_map_t firmware;
static physmem_map_t physical, saved_physical;
static bool available = true;
static unsigned int parses, calls, sender;
static int claim_id = -1, corrupt = -1;
static unsigned char corruption;
static bool forced;
static orgos_ipc_result_t forced_result;
static el0_context_info_t contexts[2];
static char output[65536];
static size_t used, output_limit;
uint64_t timer_now_us(void) { return 0; }
static bool output_failed;
static bool parsing, launched_usb, launched_memory, launched_irq, launched_audit;
static unsigned int launches, launched_id;
static bool launched_midi, launched_msi, launched_hardware, launched_provision;

// Trusted launch parser only: malformed options must never reach admission.
console_session_launch_result_t console_session_launch(unsigned int id,
    bool usb, bool memory, bool irq_control, bool audit_control,
    bool midi_policy, bool msi_control, bool usb_hardware, bool midi_provision) {
  launched_provision=midi_provision;
  launched_hardware = usb_hardware;
  launched_midi=midi_policy; launched_msi=msi_control;
  launched_irq = irq_control; launched_audit = audit_control;
  assert(parsing);
  launches++; launched_id = id; launched_usb = usb; launched_memory = memory;
  return CONSOLE_SESSION_INELIGIBLE;
}
terminal_info_t terminal_get_info(void) { return (terminal_info_t){0}; }
bool console_recovery_active(void) { return false; }
uint32_t console_recovery_discards(void) { return 0; }
void console_puts(const char *text) { (void)text; assert(parsing); }
void console_printf(const char *fmt, ...) { (void)fmt; assert(parsing); }

static void launch_arguments(void) {
  parsing = true;
  const struct { const char *args; unsigned int id; bool usb, memory, irq, audit; } valid[] = {
    {"console", 0, false, false, false, false}, {"console 1", 1, false, false, false, false},
    {"console usb-policy", 0, true, false, false, false},
    {"console memory-observe", 0, false, true, false, false},
    {"console 1 usb-policy memory-observe", 1, true, true, false, false},
    {"console 0 memory-observe usb-policy", 0, true, true, false, false},
    {"console 1 irq-control audit-control", 1, false, false, true, true},
    {"console audit-control memory-observe irq-control usb-policy",
      0, true, true, true, true}
  };
  for (unsigned int i = 0; i < sizeof(valid)/sizeof(valid[0]); i++) {
    unsigned int before = launches;
    cmd_terminal(valid[i].args);
    assert(launches == before + 1 && launched_id == valid[i].id &&
        launched_usb == valid[i].usb && launched_memory == valid[i].memory &&
        launched_irq == valid[i].irq && launched_audit == valid[i].audit);
  }
  unsigned int before_new = launches;
  cmd_terminal("console 0 midi-policy msi-control");
  assert(launches == before_new + 1 && launched_midi && launched_msi &&
      !launched_usb && !launched_memory && !launched_irq && !launched_audit);
  cmd_terminal("console midi-provision");
  assert(launched_provision && !launched_hardware && !launched_midi &&
      !launched_memory && !launched_usb && !launched_msi);
  cmd_terminal("console usb-hardware");
  assert(launched_hardware && !launched_usb && !launched_memory &&
      !launched_midi && !launched_msi);
  cmd_terminal("console msi-control");
  assert(launched_msi && !launched_midi);
  const char *invalid[] = {"console 2", "console -1", "console 4294967296",
    "console 0x1", "console usb-policy 1", "console 1 usb-policy usb-policy",
    "console memory-observe memory-observe", "console memory-observe x",
    "console 1 memory-observe 0", "console USB-POLICY",
    "console irq-control irq-control", "console audit-control audit-control",
    "console irq-control 1", "console audit-control x",
    "console midi-provision midi-provision", "console midi-provision junk",
    "console usb-hardware usb-hardware", "console usb-hardware extra",
    "console midi-policy midi-policy", "console msi-control msi-control",
    "console midi-policy 1", "console 0 msi-control extra"};
  for (unsigned int i = 0; i < sizeof(invalid)/sizeof(invalid[0]); i++) {
    unsigned int before = launches;
    cmd_terminal(invalid[i]);
    assert(launches == before);
  }
  parsing = false;
}

bool fdt_get_memory_map(fdt_memory_map_t *map) {
  parses++;
  if (!available) return false;
  *map = firmware;
  return true;
}
const physmem_map_t *physmem_get_map(void) { return available ? &physical : NULL; }
uint64_t mmu_ram_mapped_bytes(void) { return available ? 0x12345000 : 0; }
bool el0_context_get_info(unsigned int id, el0_context_info_t *info) {
  if (id >= 2 || !info) return false;
  *info = contexts[id]; return true;
}
bool el0_context_instance_live(unsigned int id, uint64_t instance) {
  return id < 2 && instance && contexts[id].instance == instance &&
      contexts[id].lifetime == EL0_INSTANCE_LIVE;
}
bool el0_context_foreground_quiescent(void) { return claim_id < 0; }
bool el0_context_user_memory_ready(unsigned int id) { return id < 2; }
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

// Unrelated command handlers are linked only to exercise the real dispatcher.
orgos_context_result_t orgos_get_context_id(void) {
  return (orgos_context_result_t){0, sender};
}
orgos_uptime_result_t orgos_get_uptime(void) { return (orgos_uptime_result_t){0}; }
orgos_usb_auto_result_t orgos_usb_get_auto_status(void) {
  return (orgos_usb_auto_result_t){.status = SYSCALL_ENOSYS};
}
orgos_status_t orgos_usb_set_auto_enabled(bool enabled) {
  (void)enabled; return SYSCALL_EACCES;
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
static console_command_result_t command(const char *text, size_t limit) {
  char line[256];
  assert(strlen(text) < sizeof(line));
  strcpy(line, text);
  used = 0; output[0] = 0; output_limit = limit; output_failed = false;
  return console_command_dispatch(line, emit);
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
    size_t capacity = op == 0 ? 136 : op == 1 ? 16 : 32;
    rejected(op, request, length + 1, capacity, SYSCALL_EINVAL);
    if (length) rejected(op, request, length - 1, capacity, SYSCALL_EINVAL);
    rejected(op, request, length, capacity - 1, SYSCALL_ENOBUFS);
    if (op >= 2) {
      request[4] = 1; rejected(op, request, length, capacity, SYSCALL_EINVAL);
      request[4] = 0; request[3] = 0xff;
      rejected(op, request, length, capacity, SYSCALL_EINVAL); request[3] = 0;
    }
  }
  rejected(6, NULL, 0, 136, SYSCALL_ENOSYS);
  rejected(UINT64_MAX, NULL, 0, 136, SYSCALL_ENOSYS);
  rejected(1ULL << 32, NULL, 0, 136, SYSCALL_ENOSYS);
  sender = 1;
  orgos_memory_summary_result_t public = orgos_memory_get_summary();
  assert(!public.call.status && !public.call.bad_reply);
  for (uint64_t op = 1; op < 6; op++)
    rejected(op, NULL, 0, 0, SYSCALL_EACCES);
  sender = 0;
  contexts[0].workload = EL0_WORKLOAD_DIAGNOSTIC;
  rejected(0, NULL, 0, 136, SYSCALL_EACCES);
  contexts[0].workload = EL0_WORKLOAD_APPLICATION;
}

static void malformed(void) {
  forced = true;
  const orgos_ipc_result_t failures[] = {{0, 135}, {0, 137}, {1, 0},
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
  const unsigned int offsets[] = {0,1,2,3,4,5,6,7,88,89,90,91,92,93,94,95};
  for (unsigned int i = 0; i < sizeof(offsets)/sizeof(offsets[0]); i++) {
    corrupt = offsets[i]; corruption = 2;
    assert(orgos_memory_get_summary().call.bad_reply);
  }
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
  const char *commands[] = {"memory", "fdt memory", "physmem", "page"};
  for (unsigned int i = 0; i < 4; i++) {
    assert(command(commands[i], sizeof(output) - 1) == COMMAND_CONTINUE);
    size_t length = used;
    for (size_t n = 0; n < length; n += 37) {
      assert(command(commands[i], n) == COMMAND_OUTPUT_ERROR);
      assert(output_failed && used == n);
    }
  }
  const char *invalid[] = {"memory x", "fdt bogus", "fdt memory x", "physmem x", "page test"};
  for (unsigned int i = 0; i < 5; i++) {
    unsigned int before = calls;
    assert(command(invalid[i], sizeof(output)-1) == COMMAND_CONTINUE);
    assert(calls == before && strstr(output, "Usage:"));
  }
  sender = 1;
  assert(command("memory", sizeof(output)-1) == COMMAND_CONTINUE);
  assert(strstr(output, "restricted") && !strstr(output, "Startup ARM base/end"));
  unsigned int before = calls;
  assert(command("fdt memory", sizeof(output)-1) == COMMAND_CONTINUE);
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
  for (unsigned int id = 0; id < 2; id++)
    contexts[id] = (el0_context_info_t){.instance = id + 1,
      .state = EL0_CONTEXT_READY, .lifetime = EL0_INSTANCE_LIVE,
      .workload = EL0_WORKLOAD_APPLICATION};
  assert(memory_observation_authority_grant(0));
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
  }
  inventories(); protocol(); presentation(); launch_arguments();
  // Malformed decoder fixtures, independent of valid observation availability.
  output_failed = false;
  malformed();
  corrupt = -1;
  assert(parses == 1 && !memcmp(&physical, &saved_physical, sizeof(physical)));
  if (argc == 1) {
    assert(command("memory", sizeof(output)-1) == COMMAND_CONTINUE);
    puts("Native rendering of EL0 command handlers (not target execution):");
    fputs(output, stdout);
  }
  puts("Memory information: service/client/commands/accounting/protection PASS");
  return 0;
}
