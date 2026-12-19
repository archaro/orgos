#include "system_commands.h"
#include "memory_commands.h"
#include "presentation.h"
#include "args.h"
#include <orgos/system.h>

typedef enum { DISPLAY_OK, DISPLAY_STOP, DISPLAY_ABSENT, DISPLAY_OUTPUT_ERROR } display_t;
static console_command_result_t finish(display_t d) {
  return d == DISPLAY_OUTPUT_ERROR ? COMMAND_OUTPUT_ERROR : COMMAND_CONTINUE;
}
static display_t unavailable(console_command_output_t output,
    orgos_system_call_t call, uint32_t result) {
  const char *reason = call.bad_reply ? "malformed service reply" :
      call.status == SYSCALL_EACCES ? "restricted: grant required" :
      call.status ? "service/transport failure" :
      result == IPC_SYSTEM_STALE ? "instance changed; inspect again" :
      result == IPC_SYSTEM_END ? "end of inventory" :
      result == IPC_SYSTEM_ABSENT ? "no retained record" : "unavailable/unsupported";
  return formatted(output, "  %s\r\n", reason) ? (call.status || result == IPC_SYSTEM_STALE ?
      DISPLAY_STOP : DISPLAY_ABSENT) :
      DISPLAY_OUTPUT_ERROR;
}
static const char *execution_state(uint64_t n) {
  static const char *const names[] = {"EMPTY", "READY", "RUNNING", "YIELDED",
    "EXITED", "FAULTED", "SYSCALL", "INTERRUPTED"};
  return n < 8 ? names[n] : "invalid";
}
static const char *reclamation(uint64_t n) {
  static const char *const names[] = {"not requested", "PENDING", "BLOCKED", "COMPLETE"};
  return n < 4 ? names[n] : "invalid";
}
static const char *control_outcome(uint64_t n) {
  static const char *const names[] = {"no request", "PENDING", "COMPLETED",
    "REJECTED", "FAILED", "CANCELED"};
  return n < 6 ? names[n] : "invalid";
}

static const char *workload_name(uint64_t n) {
  return n == 2 ? "APPLICATION" : n == 1 ? "DIAGNOSTIC" : "NONE";
}
static const char *lifetime_name(uint64_t n) {
  return n == 2 ? "TERMINATED" : n == 1 ? "LIVE" : "NONE";
}
static const char *termination_name(uint64_t n) {
  static const char *const names[] = {"NONE", "EXIT", "FAULT", "TRUSTED", "WATCHDOG"};
  return n < 5 ? names[n] : "invalid";
}
static const char *completion_name(uint64_t n) {
  return n == 2 ? "APPLICATION_EXIT" : n == 1 ? "DIAGNOSTIC" : "NONE";
}
static const char *terminal_name(uint64_t n) {
  static const char *const names[] = {"KERNEL", "GRANT_PENDING", "APPLICATION", "RECLAIM_PENDING"};
  return n < 4 ? names[n] : "invalid";
}

static bool mean(console_command_output_t output, const char *label,
    uint64_t total, uint64_t samples) {
  if (!samples) return formatted(output, "  %s: no samples\r\n", label);
  return formatted(output, "  %s: %llu us\r\n", label,
      (unsigned long long)(total / samples));
}

static display_t show_fdt_info(console_command_output_t output) {
  orgos_system_fdt_info_result_t r = orgos_system_get_fdt_info();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Fdt info (cached firmware):\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  total size: %llu\r\n",
          (unsigned long long)r.info.total_size)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  version: %llu\r\n",
          (unsigned long long)r.info.version)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  compatible version: %llu\r\n",
          (unsigned long long)r.info.compatible_version)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  structure offset: %llu\r\n",
          (unsigned long long)r.info.structure_offset)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  strings offset: %llu\r\n",
          (unsigned long long)r.info.strings_offset)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  reservations offset: %llu\r\n",
          (unsigned long long)r.info.reservations_offset)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  structure size: %llu\r\n",
          (unsigned long long)r.info.structure_size)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  strings size: %llu\r\n",
          (unsigned long long)r.info.strings_size)) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_fdt_addresses(console_command_output_t output) {
  orgos_system_fdt_addresses_result_t r = orgos_system_get_fdt_addresses();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Fdt addresses (cached firmware):\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  original pa: 0x%016llx\r\n",
          (unsigned long long)r.info.original_pa)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  copy pa: 0x%016llx\r\n",
          (unsigned long long)r.info.copy_pa)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  copy va: 0x%016llx\r\n",
          (unsigned long long)r.info.copy_va)) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_fdt_dma(console_command_output_t output,
    const orgos_system_fdt_dma_result_t *r) {
  if (r->call.status || r->result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r->call, r->result);
  if (!text(output, "Fdt dma (cached firmware):\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  child cells: %llu\r\n",
          (unsigned long long)r->info.child_cells)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  parent cells: %llu\r\n",
          (unsigned long long)r->info.parent_cells)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  size cells: %llu\r\n",
          (unsigned long long)r->info.size_cells)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  dma count: %llu\r\n",
          (unsigned long long)r->info.dma_count)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  scb count: %llu\r\n",
          (unsigned long long)r->info.scb_count)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  decoded: %s\r\n",
          r->info.decoded ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  decoded bytes: %llu\r\n",
          (unsigned long long)r->info.decoded_bytes)) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_fdt_dma_cell(console_command_output_t output, uint32_t index) {
  orgos_system_fdt_dma_cell_result_t r = orgos_system_get_fdt_dma_cell(index);
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Fdt dma cell (cached firmware):\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  index: %llu\r\n",
          (unsigned long long)r.info.index)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  kind: %s\r\n",
          r.info.kind ? "brcm,scb-sizes" : "dma-ranges")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  value: 0x%016llx\r\n",
          (unsigned long long)r.info.value)) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_fdt_dma_decoded(console_command_output_t output) {
  orgos_system_fdt_dma_decoded_result_t r = orgos_system_get_fdt_dma_decoded();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Fdt dma decoded (cached firmware):\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  space code: 0x%016llx\r\n",
          (unsigned long long)r.info.space_code)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  bus base: 0x%016llx\r\n",
          (unsigned long long)r.info.bus_base)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  cpu base: 0x%016llx\r\n",
          (unsigned long long)r.info.cpu_base)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  bytes: %llu\r\n",
          (unsigned long long)r.info.bytes)) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_cache(console_command_output_t output) {
  orgos_system_cache_result_t r = orgos_system_get_cache();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Cache:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  data line bytes: %llu\r\n",
          (unsigned long long)r.info.data_line)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  instruction line bytes: %llu\r\n",
          (unsigned long long)r.info.instruction_line)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  data enabled: %s\r\n",
          r.info.data_enabled ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  instruction enabled: %s\r\n",
          r.info.instruction_enabled ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  idc: %s\r\n",
          r.info.idc ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  dic: %s\r\n",
          r.info.dic ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  l1 instruction policy: %llu\r\n",
          (unsigned long long)r.info.l1_instruction_policy)) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_cache_registers(console_command_output_t output) {
  orgos_system_cache_registers_result_t r = orgos_system_get_cache_registers();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Cache registers:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  ctr: 0x%016llx\r\n",
          (unsigned long long)r.info.ctr)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  sctlr: 0x%016llx\r\n",
          (unsigned long long)r.info.sctlr)) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_irq(console_command_output_t output) {
  orgos_system_irq_result_t r = orgos_system_get_irq();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Irq:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  handled: %llu\r\n",
          (unsigned long long)r.info.handled)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  uart overruns: %llu\r\n",
          (unsigned long long)r.info.uart_overruns)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  uart discards: %llu\r\n",
          (unsigned long long)r.info.uart_discards)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  watchdog ready: %s\r\n",
          r.info.watchdog_ready ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.watchdog_ready) && !formatted(output, "  frequency: %llu\r\n",
          (unsigned long long)r.info.frequency)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.watchdog_ready) && !formatted(output, "  budget ticks: %llu\r\n",
          (unsigned long long)r.info.budget_ticks)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  arms: %llu\r\n",
          (unsigned long long)r.info.arms)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  returns: %llu\r\n",
          (unsigned long long)r.info.returns)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  timeouts: %llu\r\n",
          (unsigned long long)r.info.timeouts)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  stale irqs: %llu\r\n",
          (unsigned long long)r.info.stale_irqs)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  max return ticks: %llu\r\n",
          (unsigned long long)r.info.max_return_ticks)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  max arm ticks: %llu\r\n",
          (unsigned long long)r.info.max_arm_ticks)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  max disarm ticks: %llu\r\n",
          (unsigned long long)r.info.max_disarm_ticks)) return DISPLAY_OUTPUT_ERROR;
  if (!r.info.watchdog_ready && !text(output, "  Watchdog configuration: unavailable.\r\n"))
    return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_irq_record(console_command_output_t output, uint32_t index) {
  orgos_system_irq_record_result_t r = orgos_system_get_irq_record(index);
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Irq record (retained evidence):\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  path: %s\r\n",
          r.info.path ? "EL0t" : "EL1h")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  observed: %s\r\n",
          r.info.observed ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  complete: %s\r\n",
          r.info.complete ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  verified: %s\r\n",
          r.info.verified ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  source: 0x%016llx\r\n",
          (unsigned long long)r.info.source)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  redirected: %s\r\n",
          r.info.redirected ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  entry: %llu\r\n",
          (unsigned long long)r.info.entry)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  handler: 0x%016llx\r\n",
          (unsigned long long)r.info.handler)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  handler pa: 0x%016llx\r\n",
          (unsigned long long)r.info.handler_pa)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  handler sp: 0x%016llx\r\n",
          (unsigned long long)r.info.handler_sp)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  stack pa: 0x%016llx\r\n",
          (unsigned long long)r.info.stack_pa)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  interrupted pc: 0x%016llx\r\n",
          (unsigned long long)r.info.interrupted_pc)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  interrupted pa: 0x%016llx\r\n",
          (unsigned long long)r.info.interrupted_pa)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  interrupted sp: 0x%016llx\r\n",
          (unsigned long long)r.info.interrupted_sp)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  interrupted pstate: 0x%016llx\r\n",
          (unsigned long long)r.info.interrupted_pstate)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  count before: %llu\r\n",
          (unsigned long long)r.info.count_before)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  count after: %llu\r\n",
          (unsigned long long)r.info.count_after)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  vbar: 0x%016llx\r\n",
          (unsigned long long)r.info.vbar)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  ttbr0: 0x%016llx\r\n",
          (unsigned long long)r.info.ttbr0)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  ttbr1: 0x%016llx\r\n",
          (unsigned long long)r.info.ttbr1)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  continuation pc: 0x%016llx\r\n",
          (unsigned long long)r.info.continuation_pc)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  continuation sp: 0x%016llx\r\n",
          (unsigned long long)r.info.continuation_sp)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  continuation pstate: 0x%016llx\r\n",
          (unsigned long long)r.info.continuation_pstate)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  returned ttbr0: 0x%016llx\r\n",
          (unsigned long long)r.info.returned_ttbr0)) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_irq_request(console_command_output_t output, uint32_t action) {
  orgos_system_irq_request_result_t r = orgos_system_request_irq(action);
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Irq request:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  outcome: %s\r\n",
          control_outcome(r.info.outcome))) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  action: %llu\r\n",
          (unsigned long long)r.info.action)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  serial: %llu\r\n",
          (unsigned long long)r.info.serial)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  reason: %llu\r\n",
          (unsigned long long)r.info.reason)) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_irq_request_status(console_command_output_t output) {
  orgos_system_irq_request_status_result_t r = orgos_system_get_irq_request_status();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Irq request status (retained evidence):\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  outcome: %s\r\n",
          control_outcome(r.info.outcome))) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  action: %llu\r\n",
          (unsigned long long)r.info.action)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  serial: %llu\r\n",
          (unsigned long long)r.info.serial)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  reason: %llu\r\n",
          (unsigned long long)r.info.reason)) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_context(console_command_output_t output, uint32_t id, uint64_t instance, uint64_t *observed_instance) {
  orgos_system_context_result_t r = orgos_system_get_context(id, instance);
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  *observed_instance = r.info.instance;
  if (r.info.state == IPC_SYSTEM_CONTEXT_EMPTY)
    return formatted(output, "Context %llu: EMPTY (no instance)\r\n",
        (unsigned long long)r.info.id) ? DISPLAY_OK : DISPLAY_OUTPUT_ERROR;
  if (!text(output, "Context:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  id: %llu\r\n",
          (unsigned long long)r.info.id)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  instance: %llu\r\n",
          (unsigned long long)r.info.instance)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  state: %s\r\n",
          execution_state(r.info.state))) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  workload: %s\r\n",
          workload_name(r.info.workload))) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  lifetime: %s\r\n",
          lifetime_name(r.info.lifetime))) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  reclamation: %s\r\n",
          reclamation(r.info.reclamation))) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  termination: %s\r\n",
          termination_name(r.info.termination))) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  completion: %s\r\n",
          completion_name(r.info.completion))) return DISPLAY_OUTPUT_ERROR;
  if (r.info.completion == IPC_SYSTEM_COMPLETION_APPLICATION_EXIT &&
      !formatted(output, "  exit status: %lld\r\n",
          (long long)(r.info.exit_status <= INT32_MAX ?
           (int64_t)r.info.exit_status : (int64_t)r.info.exit_status - (1LL << 32)))) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  resumptions: %llu\r\n",
          (unsigned long long)r.info.resumptions)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  yields: %llu\r\n",
          (unsigned long long)r.info.yields)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  live application: %s\r\n",
          r.info.live_application ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_context_mapping(console_command_output_t output, uint32_t id, uint64_t instance) {
  orgos_system_context_mapping_result_t r = orgos_system_get_context_mapping(id, instance);
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Context mapping (retained evidence):\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  id: %llu\r\n",
          (unsigned long long)r.info.id)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  instance: %llu\r\n",
          (unsigned long long)r.info.instance)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  virtual stack: 0x%016llx\r\n",
          (unsigned long long)r.info.virtual_stack)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  physical stack: 0x%016llx\r\n",
          (unsigned long long)r.info.physical_stack)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  physical data: 0x%016llx\r\n",
          (unsigned long long)r.info.physical_data)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  root: 0x%016llx\r\n",
          (unsigned long long)r.info.root)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  stack checked: %s\r\n",
          r.info.stack_checked ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  stack valid: %s\r\n",
          r.info.stack_valid ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.stack_checked) && !formatted(output, "  read pa: 0x%016llx\r\n",
          (unsigned long long)r.info.read_pa)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.stack_checked) && !formatted(output, "  write pa: 0x%016llx\r\n",
          (unsigned long long)r.info.write_pa)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.switch_checked) && !formatted(output, "  space ok: %s\r\n",
          r.info.space_ok ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.switch_checked) && !formatted(output, "  entered root: 0x%016llx\r\n",
          (unsigned long long)r.info.entered_root)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.switch_checked) && !formatted(output, "  trapped root: 0x%016llx\r\n",
          (unsigned long long)r.info.trapped_root)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.switch_checked) && !formatted(output, "  restored root: 0x%016llx\r\n",
          (unsigned long long)r.info.restored_root)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  kernel failures: 0x%016llx\r\n",
          (unsigned long long)r.info.kernel_failures)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  result: 0x%016llx\r\n",
          (unsigned long long)r.info.result)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  expected daif: 0x%016llx\r\n",
          (unsigned long long)r.info.expected_daif)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  switch checked: %s\r\n",
          r.info.switch_checked ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!r.info.stack_checked && !text(output, "  Stack translation evidence: not probed.\r\n"))
    return DISPLAY_OUTPUT_ERROR;
  if (!r.info.switch_checked && !text(output, "  Address-switch evidence: not observed.\r\n"))
    return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_context_fault(console_command_output_t output, uint32_t id, uint64_t instance) {
  orgos_system_context_fault_result_t r = orgos_system_get_context_fault(id, instance);
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Context fault (retained evidence):\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  id: %llu\r\n",
          (unsigned long long)r.info.id)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  instance: %llu\r\n",
          (unsigned long long)r.info.instance)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  far valid: %s\r\n",
          r.info.far_valid ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  pc: 0x%016llx\r\n",
          (unsigned long long)r.info.pc)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  sp: 0x%016llx\r\n",
          (unsigned long long)r.info.sp)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  esr: 0x%016llx\r\n",
          (unsigned long long)r.info.esr)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  pstate: 0x%016llx\r\n",
          (unsigned long long)r.info.pstate)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.far_valid) && !formatted(output, "  far: 0x%016llx\r\n",
          (unsigned long long)r.info.far)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  ec: 0x%016llx\r\n",
          (unsigned long long)r.info.ec)) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_context_timeout(console_command_output_t output, uint32_t id, uint64_t instance) {
  orgos_system_context_timeout_result_t r = orgos_system_get_context_timeout(id, instance);
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Context timeout (retained evidence):\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  id: %llu\r\n",
          (unsigned long long)r.info.id)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  instance: %llu\r\n",
          (unsigned long long)r.info.instance)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  pc: 0x%016llx\r\n",
          (unsigned long long)r.info.pc)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  sp: 0x%016llx\r\n",
          (unsigned long long)r.info.sp)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  pstate: 0x%016llx\r\n",
          (unsigned long long)r.info.pstate)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  entry: %llu\r\n",
          (unsigned long long)r.info.entry)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  started: %llu\r\n",
          (unsigned long long)r.info.started)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  deadline: %llu\r\n",
          (unsigned long long)r.info.deadline)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  irq at: %llu\r\n",
          (unsigned long long)r.info.irq_at)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  continued at: %llu\r\n",
          (unsigned long long)r.info.continued_at)) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_context_diagnostic(console_command_output_t output, uint32_t id, uint64_t instance) {
  orgos_system_context_diagnostic_result_t r = orgos_system_get_context_diagnostic(id, instance);
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!r.info.applicable)
    return text(output, "Calculation diagnostic: not applicable\r\n") ?
        DISPLAY_OK : DISPLAY_OUTPUT_ERROR;
  if (!text(output, "Context diagnostic (retained evidence):\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  id: %llu\r\n",
          (unsigned long long)r.info.id)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  instance: %llu\r\n",
          (unsigned long long)r.info.instance)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  applicable: %s\r\n",
          r.info.applicable ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  context failures: 0x%016llx\r\n",
          (unsigned long long)r.info.context_failures)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  stack ok: %s\r\n",
          r.info.stack_ok ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  passed: %s\r\n",
          r.info.passed ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  fault test: %s\r\n",
          r.info.fault_test ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  fault passed: %s\r\n",
          r.info.fault_passed ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  cross test: %s\r\n",
          r.info.cross_test ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  alias test: %s\r\n",
          r.info.alias_test ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_terminal(console_command_output_t output) {
  orgos_system_terminal_result_t r = orgos_system_get_terminal();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Terminal:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  state: %s\r\n",
          terminal_name(r.info.state))) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  associated: %s\r\n",
          r.info.associated ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  transitions: %llu\r\n",
          (unsigned long long)r.info.transitions)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  uart overruns: %llu\r\n",
          (unsigned long long)r.info.uart_overruns)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  uart discards: %llu\r\n",
          (unsigned long long)r.info.uart_discards)) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_terminal_owner(console_command_output_t output) {
  orgos_system_terminal_owner_result_t r = orgos_system_get_terminal_owner();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Terminal owner:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  state: %s\r\n",
          terminal_name(r.info.state))) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  context id: %llu\r\n",
          (unsigned long long)r.info.context_id)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  instance: %llu\r\n",
          (unsigned long long)r.info.instance)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  reclamation: %s\r\n",
          reclamation(r.info.reclamation))) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  transitions: 0x%016llx\r\n",
          (unsigned long long)r.info.transitions)) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_mapping(console_command_output_t output) {
  orgos_system_mapping_result_t r = orgos_system_get_mapping();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Mapping:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  enabled: %s\r\n",
          r.info.enabled ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  physical bits: %llu\r\n",
          (unsigned long long)r.info.physical_bits)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  granule 4k: %s\r\n",
          r.info.granule_4k ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  image capacity: %llu\r\n",
          (unsigned long long)r.info.image_capacity)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  image bytes: %llu\r\n",
          (unsigned long long)r.info.image_bytes)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  protected bytes: %llu\r\n",
          (unsigned long long)r.info.protected_bytes)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  table capacity: %llu\r\n",
          (unsigned long long)r.info.table_capacity)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  table count: %llu\r\n",
          (unsigned long long)r.info.table_count)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  kernel stack bytes: %llu\r\n",
          (unsigned long long)r.info.kernel_stack_bytes)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  contexts: %llu\r\n",
          (unsigned long long)r.info.contexts)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  user window bytes: %llu\r\n",
          (unsigned long long)r.info.user_window_bytes)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  kernel valid: %s\r\n",
          r.info.kernel_valid ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_mapping_registers(console_command_output_t output) {
  orgos_system_mapping_registers_result_t r = orgos_system_get_mapping_registers();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Mapping registers:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  sctlr: 0x%016llx\r\n",
          (unsigned long long)r.info.sctlr)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  tcr: 0x%016llx\r\n",
          (unsigned long long)r.info.tcr)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  mair: 0x%016llx\r\n",
          (unsigned long long)r.info.mair)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  ttbr0: 0x%016llx\r\n",
          (unsigned long long)r.info.ttbr0)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  ttbr1: 0x%016llx\r\n",
          (unsigned long long)r.info.ttbr1)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  vbar: 0x%016llx\r\n",
          (unsigned long long)r.info.vbar)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  image base: 0x%016llx\r\n",
          (unsigned long long)r.info.image_base)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  image end: 0x%016llx\r\n",
          (unsigned long long)r.info.image_end)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  stack base: 0x%016llx\r\n",
          (unsigned long long)r.info.stack_base)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  stack top: 0x%016llx\r\n",
          (unsigned long long)r.info.stack_top)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  foreground pc: 0x%016llx\r\n",
          (unsigned long long)r.info.foreground_pc)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  foreground sp: 0x%016llx\r\n",
          (unsigned long long)r.info.foreground_sp)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  foreground pc valid: %s\r\n",
          r.info.foreground_pc_valid ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  foreground stack valid: %s\r\n",
          r.info.foreground_stack_valid ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.foreground_pc_valid) && !formatted(output, "  foreground pc pa: 0x%016llx\r\n",
          (unsigned long long)r.info.foreground_pc_pa)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.foreground_stack_valid) && !formatted(output, "  foreground stack pa: 0x%016llx\r\n",
          (unsigned long long)r.info.foreground_stack_pa)) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_application_layout(console_command_output_t output) {
  orgos_system_application_layout_result_t r = orgos_system_get_application_layout();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Application layout:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  text capacity: %llu\r\n",
          (unsigned long long)r.info.text_capacity)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  text occupied: %llu\r\n",
          (unsigned long long)r.info.text_occupied)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  text mapped: %llu\r\n",
          (unsigned long long)r.info.text_mapped)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  text copy: %llu\r\n",
          (unsigned long long)r.info.text_copy)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  constants capacity: %llu\r\n",
          (unsigned long long)r.info.constants_capacity)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  constants occupied: %llu\r\n",
          (unsigned long long)r.info.constants_occupied)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  constants mapped: %llu\r\n",
          (unsigned long long)r.info.constants_mapped)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  constants copy: %llu\r\n",
          (unsigned long long)r.info.constants_copy)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  writable capacity: %llu\r\n",
          (unsigned long long)r.info.writable_capacity)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  initialized bytes: %llu\r\n",
          (unsigned long long)r.info.initialized_bytes)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  bss bytes: %llu\r\n",
          (unsigned long long)r.info.bss_bytes)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  writable mapped: %llu\r\n",
          (unsigned long long)r.info.writable_mapped)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  writable copy: %llu\r\n",
          (unsigned long long)r.info.writable_copy)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  stack capacity: %llu\r\n",
          (unsigned long long)r.info.stack_capacity)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  stack mapped: %llu\r\n",
          (unsigned long long)r.info.stack_mapped)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  stack copy: %llu\r\n",
          (unsigned long long)r.info.stack_copy)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  payload bytes: %llu\r\n",
          (unsigned long long)r.info.payload_bytes)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  stack occupied known: %s\r\n",
          r.info.stack_occupied_known ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!text(output, "  Occupied stack content: untracked.\r\n")) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_application_region(console_command_output_t output, uint32_t index) {
  orgos_system_application_region_result_t r = orgos_system_get_application_region(index);
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Application region:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  index: %llu\r\n",
          (unsigned long long)r.info.index)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  capacity start: 0x%016llx\r\n",
          (unsigned long long)r.info.capacity_start)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  capacity end: 0x%016llx\r\n",
          (unsigned long long)r.info.capacity_end)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.occupied_known) && !formatted(output, "  occupied start: 0x%016llx\r\n",
          (unsigned long long)r.info.occupied_start)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.occupied_known) && !formatted(output, "  occupied end: 0x%016llx\r\n",
          (unsigned long long)r.info.occupied_end)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  mapped start: 0x%016llx\r\n",
          (unsigned long long)r.info.mapped_start)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  mapped end: 0x%016llx\r\n",
          (unsigned long long)r.info.mapped_end)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  copy start: 0x%016llx\r\n",
          (unsigned long long)r.info.copy_start)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  copy end: 0x%016llx\r\n",
          (unsigned long long)r.info.copy_end)) return DISPLAY_OUTPUT_ERROR;
  if ((index == IPC_SYSTEM_REGION_WRITABLE) && !formatted(output, "  initialized bytes: %llu\r\n",
          (unsigned long long)r.info.initialized_bytes)) return DISPLAY_OUTPUT_ERROR;
  if ((index == IPC_SYSTEM_REGION_WRITABLE) && !formatted(output, "  bss start: 0x%016llx\r\n",
          (unsigned long long)r.info.bss_start)) return DISPLAY_OUTPUT_ERROR;
  if ((index == IPC_SYSTEM_REGION_WRITABLE) && !formatted(output, "  bss end: 0x%016llx\r\n",
          (unsigned long long)r.info.bss_end)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  occupied known: %s\r\n",
          r.info.occupied_known ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  occupied known: %s\r\n",
          r.info.occupied_known ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!r.info.occupied_known && !text(output, "  Occupied stack content: untracked.\r\n"))
    return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_audit(console_command_output_t output) {
  orgos_system_audit_result_t r = orgos_system_get_audit();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Audit:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  active: %s\r\n",
          r.info.active ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  calls: %llu\r\n",
          (unsigned long long)r.info.calls)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  failures: %llu\r\n",
          (unsigned long long)r.info.failures)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  total us: %llu\r\n",
          (unsigned long long)r.info.total_us)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  max us: %llu\r\n",
          (unsigned long long)r.info.max_us)) return DISPLAY_OUTPUT_ERROR;
  if (!mean(output, "mean audit", r.info.total_us, r.info.calls))
    return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_audit_control(console_command_output_t output, uint32_t action) {
  orgos_system_audit_control_result_t r = orgos_system_set_audit_control(action);
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Audit control:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  active: %s\r\n",
          r.info.active ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  calls: %llu\r\n",
          (unsigned long long)r.info.calls)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  failures: %llu\r\n",
          (unsigned long long)r.info.failures)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  total us: %llu\r\n",
          (unsigned long long)r.info.total_us)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  max us: %llu\r\n",
          (unsigned long long)r.info.max_us)) return DISPLAY_OUTPUT_ERROR;
  if (!mean(output, "mean audit", r.info.total_us, r.info.calls))
    return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_pci(console_command_output_t output) {
  orgos_system_pci_result_t r = orgos_system_get_pci();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Pci:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  root complex: %s\r\n",
          r.info.root_complex ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  link up: %s\r\n",
          r.info.link_up ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.root_complex && r.info.link_up) && !formatted(output, "  root vendor: %llu\r\n",
          (unsigned long long)r.info.root_vendor)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.root_complex && r.info.link_up) && !formatted(output, "  root device: %llu\r\n",
          (unsigned long long)r.info.root_device)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.root_complex && r.info.link_up) && !formatted(output, "  secondary bus: %llu\r\n",
          (unsigned long long)r.info.secondary_bus)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.root_complex && r.info.link_up) && !formatted(output, "  subordinate bus: %llu\r\n",
          (unsigned long long)r.info.subordinate_bus)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  endpoint present: %s\r\n",
          r.info.endpoint_present ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.endpoint_present) && !formatted(output, "  endpoint vendor: %llu\r\n",
          (unsigned long long)r.info.endpoint_vendor)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.endpoint_present) && !formatted(output, "  endpoint device: %llu\r\n",
          (unsigned long long)r.info.endpoint_device)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.endpoint_present) && !formatted(output, "  endpoint class: %llu\r\n",
          (unsigned long long)r.info.endpoint_class)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  xhci ready: %s\r\n",
          r.info.xhci_ready ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  usb available: %s\r\n",
          r.info.usb_available ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if ((!r.info.root_complex || !r.info.link_up) && !text(output, "  Root identity unavailable: bridge/link not ready.\r\n"))
    return DISPLAY_OUTPUT_ERROR;
  if (!r.info.endpoint_present && !text(output, "  Endpoint identity: absent/unavailable.\r\n"))
    return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_pci_registers(console_command_output_t output) {
  orgos_system_pci_registers_result_t r = orgos_system_get_pci_registers();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Pci registers:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  status: 0x%016llx\r\n",
          (unsigned long long)r.info.status)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  revision: 0x%016llx\r\n",
          (unsigned long long)r.info.revision)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.bars_valid) && !formatted(output, "  bar0: 0x%016llx\r\n",
          (unsigned long long)r.info.bar0)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.bars_valid) && !formatted(output, "  bar1: 0x%016llx\r\n",
          (unsigned long long)r.info.bar1)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  bars valid: %s\r\n",
          r.info.bars_valid ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!r.info.bars_valid && !text(output, "  BAR observation unavailable: no endpoint.\r\n"))
    return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_pci_dma(console_command_output_t output) {
  orgos_system_pci_dma_result_t r = orgos_system_get_pci_dma();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Pci dma:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  misc control: 0x%016llx\r\n",
          (unsigned long long)r.info.misc_control)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  bar2 low: 0x%016llx\r\n",
          (unsigned long long)r.info.bar2_low)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  bar2 high: 0x%016llx\r\n",
          (unsigned long long)r.info.bar2_high)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  bar3 low: 0x%016llx\r\n",
          (unsigned long long)r.info.bar3_low)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  endian control: 0x%016llx\r\n",
          (unsigned long long)r.info.endian_control)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  bar1 low: 0x%016llx\r\n",
          (unsigned long long)r.info.bar1_low)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  bar1 high: 0x%016llx\r\n",
          (unsigned long long)r.info.bar1_high)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  configured: %s\r\n",
          r.info.configured ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.configured) && !formatted(output, "  bus base: 0x%016llx\r\n",
          (unsigned long long)r.info.bus_base)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.configured) && !formatted(output, "  cpu base: 0x%016llx\r\n",
          (unsigned long long)r.info.cpu_base)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.configured) && !formatted(output, "  aperture bytes: %llu\r\n",
          (unsigned long long)r.info.aperture_bytes)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.configured) && !formatted(output, "  software limit bytes: %llu\r\n",
          (unsigned long long)r.info.software_limit_bytes)) return DISPLAY_OUTPUT_ERROR;
  if (!r.info.configured && !text(output, "  Programmed DMA window: unavailable.\r\n"))
    return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_pci_interrupts(console_command_output_t output) {
  orgos_system_pci_interrupts_result_t r = orgos_system_get_pci_interrupts();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Pci interrupts:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  interrupt line: %llu\r\n",
          (unsigned long long)r.info.interrupt_line)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  interrupt pin: %llu\r\n",
          (unsigned long long)r.info.interrupt_pin)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  capabilities: %s\r\n",
          r.info.capabilities ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  msi present: %s\r\n",
          r.info.msi_present ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  msi enabled: %s\r\n",
          r.info.msi_enabled ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  msi 64bit: %s\r\n",
          r.info.msi_64bit ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  msix present: %s\r\n",
          r.info.msix_present ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  msix enabled: %s\r\n",
          r.info.msix_enabled ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  msix masked: %s\r\n",
          r.info.msix_masked ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  capabilities scanned: %llu\r\n",
          (unsigned long long)r.info.capabilities_scanned)) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_pci_interrupt_registers(console_command_output_t output) {
  orgos_system_pci_interrupt_registers_result_t r = orgos_system_get_pci_interrupt_registers();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Pci interrupt registers:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  msi offset: 0x%016llx\r\n",
          (unsigned long long)r.info.msi_offset)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  msix offset: 0x%016llx\r\n",
          (unsigned long long)r.info.msix_offset)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  msi control: 0x%016llx\r\n",
          (unsigned long long)r.info.msi_control)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  msix control: 0x%016llx\r\n",
          (unsigned long long)r.info.msix_control)) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_msi_host(console_command_output_t output) {
  orgos_system_msi_host_result_t r = orgos_system_get_msi_host();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Msi host:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  revision: 0x%016llx\r\n",
          (unsigned long long)r.info.revision)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  target low: 0x%016llx\r\n",
          (unsigned long long)r.info.target_low)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  target high: 0x%016llx\r\n",
          (unsigned long long)r.info.target_high)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  data config: 0x%016llx\r\n",
          (unsigned long long)r.info.data_config)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  pending: 0x%016llx\r\n",
          (unsigned long long)r.info.pending)) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_msi_irq(console_command_output_t output) {
  orgos_system_msi_irq_result_t r = orgos_system_get_msi_irq();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Msi irq:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  total: %llu\r\n",
          (unsigned long long)r.info.total)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  hardware: %llu\r\n",
          (unsigned long long)r.info.hardware)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.last_time_valid) && !formatted(output, "  last time us: %llu\r\n",
          (unsigned long long)r.info.last_time_us)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  notification valid: %s\r\n",
          r.info.notification_valid ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.notification_valid) && !formatted(output, "  irq sequence: %llu\r\n",
          (unsigned long long)r.info.irq_sequence)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.notification_valid) && !formatted(output, "  last observed: %llu\r\n",
          (unsigned long long)r.info.last_observed)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.notification_valid) && !formatted(output, "  notifications: %llu\r\n",
          (unsigned long long)r.info.notifications)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.notification_valid) && !formatted(output, "  service passes: %llu\r\n",
          (unsigned long long)r.info.service_passes)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  last time valid: %s\r\n",
          r.info.last_time_valid ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_msi_irq_registers(console_command_output_t output) {
  orgos_system_msi_irq_registers_result_t r = orgos_system_get_msi_irq_registers();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Msi irq registers:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.last_status_valid) && !formatted(output, "  last status: 0x%016llx\r\n",
          (unsigned long long)r.info.last_status)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  gic valid: %s\r\n",
          r.info.gic_valid ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.gic_valid) && !formatted(output, "  enabled: %s\r\n",
          r.info.enabled ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.gic_valid) && !formatted(output, "  pending: %s\r\n",
          r.info.pending ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.gic_valid) && !formatted(output, "  edge triggered: %s\r\n",
          r.info.edge_triggered ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.gic_valid) && !formatted(output, "  priority: 0x%016llx\r\n",
          (unsigned long long)r.info.priority)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.gic_valid) && !formatted(output, "  targets: 0x%016llx\r\n",
          (unsigned long long)r.info.targets)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  host valid: %s\r\n",
          r.info.host_valid ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.host_valid) && !formatted(output, "  host pending: 0x%016llx\r\n",
          (unsigned long long)r.info.host_pending)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  last status valid: %s\r\n",
          r.info.last_status_valid ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_msi_mode(console_command_output_t output) {
  orgos_system_msi_mode_result_t r = orgos_system_get_msi_mode();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Msi mode:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  enabled: %s\r\n",
          r.info.enabled ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  faulted: %s\r\n",
          r.info.faulted ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  disarm failed: %s\r\n",
          r.info.disarm_failed ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  usb available: %s\r\n",
          r.info.usb_available ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  last rearmed: %llu\r\n",
          (unsigned long long)r.info.last_rearmed)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  rearms: %llu\r\n",
          (unsigned long long)r.info.rearms)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  failures: %llu\r\n",
          (unsigned long long)r.info.failures)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  fault stage: %llu\r\n",
          (unsigned long long)r.info.fault_stage)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  pending deferrals: %llu\r\n",
          (unsigned long long)r.info.pending_deferrals)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  unexpected pending: %llu\r\n",
          (unsigned long long)r.info.unexpected_pending)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  irq dispatches: %llu\r\n",
          (unsigned long long)r.info.irq_dispatches)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  catchup dispatches: %llu\r\n",
          (unsigned long long)r.info.catchup_dispatches)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  fallback dispatches: %llu\r\n",
          (unsigned long long)r.info.fallback_dispatches)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  skipped dispatches: %llu\r\n",
          (unsigned long long)r.info.skipped_dispatches)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  fallback progress: %llu\r\n",
          (unsigned long long)r.info.fallback_progress)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  fallback idle: %llu\r\n",
          (unsigned long long)r.info.fallback_idle)) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_msi_timing(console_command_output_t output) {
  orgos_system_msi_timing_result_t r = orgos_system_get_msi_timing();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Msi timing:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  samples: %llu\r\n",
          (unsigned long long)r.info.samples)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  total us: %llu\r\n",
          (unsigned long long)r.info.total_us)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  max us: %llu\r\n",
          (unsigned long long)r.info.max_us)) return DISPLAY_OUTPUT_ERROR;
  if (!mean(output, "mean response", r.info.total_us, r.info.samples))
    return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_msi_mode_registers(console_command_output_t output) {
  orgos_system_msi_mode_registers_result_t r = orgos_system_get_msi_mode_registers();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Msi mode registers (retained evidence):\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (r.info.fault_pending_valid && !formatted(output, "  fault pending: 0x%016llx\r\n",
          (unsigned long long)r.info.fault_pending)) return DISPLAY_OUTPUT_ERROR;
  if (r.info.rearm_valid && !formatted(output, "  last rearm iman: 0x%016llx\r\n",
          (unsigned long long)r.info.last_rearm_iman)) return DISPLAY_OUTPUT_ERROR;
  if (r.info.rearm_valid && !formatted(output, "  last rearm erdp: 0x%016llx\r\n",
          (unsigned long long)r.info.last_rearm_erdp)) return DISPLAY_OUTPUT_ERROR;
  if (!r.info.fault_pending_valid &&
      !text(output, "  Fault host pending evidence: unavailable.\r\n"))
    return DISPLAY_OUTPUT_ERROR;
  if (!r.info.rearm_valid &&
      !text(output, "  Rearm IMAN/ERDP evidence: unavailable.\r\n"))
    return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_event_dispatch(console_command_output_t output) {
  orgos_system_event_dispatch_result_t r = orgos_system_get_event_dispatch();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Event dispatch:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  calls: %llu\r\n",
          (unsigned long long)r.info.calls)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  idle: %llu\r\n",
          (unsigned long long)r.info.idle)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  progress: %llu\r\n",
          (unsigned long long)r.info.progress)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  errors: %llu\r\n",
          (unsigned long long)r.info.errors)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  zero us: %llu\r\n",
          (unsigned long long)r.info.zero_us)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  total us: %llu\r\n",
          (unsigned long long)r.info.total_us)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  max us: %llu\r\n",
          (unsigned long long)r.info.max_us)) return DISPLAY_OUTPUT_ERROR;
  if (!mean(output, "mean dispatch", r.info.total_us, r.info.calls))
    return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_event_latency(console_command_output_t output) {
  orgos_system_event_latency_result_t r = orgos_system_get_event_latency();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Event latency:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  foreground events: %llu\r\n",
          (unsigned long long)r.info.foreground_events)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  synchronous events: %llu\r\n",
          (unsigned long long)r.info.synchronous_events)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  port wait events: %llu\r\n",
          (unsigned long long)r.info.port_wait_events)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  correlated events: %llu\r\n",
          (unsigned long long)r.info.correlated_events)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  uncorrelated events: %llu\r\n",
          (unsigned long long)r.info.uncorrelated_events)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  foreground samples: %llu\r\n",
          (unsigned long long)r.info.foreground_samples)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  synchronous samples: %llu\r\n",
          (unsigned long long)r.info.synchronous_samples)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  port wait samples: %llu\r\n",
          (unsigned long long)r.info.port_wait_samples)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  latency total us: %llu\r\n",
          (unsigned long long)r.info.latency_total_us)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  latency max us: %llu\r\n",
          (unsigned long long)r.info.latency_max_us)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  foreground latency us: %llu\r\n",
          (unsigned long long)r.info.foreground_latency_us)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  synchronous latency us: %llu\r\n",
          (unsigned long long)r.info.synchronous_latency_us)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  port wait latency us: %llu\r\n",
          (unsigned long long)r.info.port_wait_latency_us)) return DISPLAY_OUTPUT_ERROR;
  if (!mean(output, "mean correlated latency", r.info.latency_total_us, r.info.correlated_events))
    return DISPLAY_OUTPUT_ERROR;
  if (!mean(output, "mean foreground latency", r.info.foreground_latency_us, r.info.foreground_samples))
    return DISPLAY_OUTPUT_ERROR;
  if (!mean(output, "mean synchronous latency", r.info.synchronous_latency_us, r.info.synchronous_samples))
    return DISPLAY_OUTPUT_ERROR;
  if (!mean(output, "mean port-wait latency", r.info.port_wait_latency_us, r.info.port_wait_samples))
    return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_msi_rearm(console_command_output_t output) {
  orgos_system_msi_rearm_result_t r = orgos_system_get_msi_rearm();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Msi rearm:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  iman pending: %llu\r\n",
          (unsigned long long)r.info.iman_pending)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  ehb busy: %llu\r\n",
          (unsigned long long)r.info.ehb_busy)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  both clear: %llu\r\n",
          (unsigned long long)r.info.both_clear)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  state failures: %llu\r\n",
          (unsigned long long)r.info.state_failures)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  post checks: %llu\r\n",
          (unsigned long long)r.info.post_checks)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  post idle: %llu\r\n",
          (unsigned long long)r.info.post_idle)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  post progress: %llu\r\n",
          (unsigned long long)r.info.post_progress)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  post failures: %llu\r\n",
          (unsigned long long)r.info.post_failures)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  post irq changes: %llu\r\n",
          (unsigned long long)r.info.post_irq_changes)) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

#define NEXT(call) do { display_t d = (call); if (d != DISPLAY_OK) return finish(d); } while (0)

console_command_result_t console_system_fdt(const char *args,
    console_command_output_t output) {
  const char *probe = args;
  if (console_arg_word(&probe, "memory")) return console_fdt_memory(args, output);
  if (console_arg_command(&args, "dma")) {
    orgos_system_fdt_dma_result_t r = orgos_system_get_fdt_dma();
    if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
      return finish(unavailable(output, r.call, r.result));
    if (!text(output, "Firmware-described DMA; not OrgOS programmed policy.\r\n"))
      return COMMAND_OUTPUT_ERROR;
    NEXT(show_fdt_dma(output, &r));
    uint64_t count = r.info.dma_count + r.info.scb_count;
    for (uint32_t i = 0; i < count; i++) NEXT(show_fdt_dma_cell(output, i));
    orgos_system_fdt_dma_cell_result_t end = orgos_system_get_fdt_dma_cell(count);
    if (end.call.status || end.result != IPC_SYSTEM_END)
      return finish(unavailable(output, end.call, end.result));
    NEXT(show_fdt_dma_decoded(output));
    return COMMAND_CONTINUE;
  }
  if (!console_arg_end(args)) return message(output, "Usage: fdt [memory|dma]\r\n");
  NEXT(show_fdt_info(output));
  return finish(show_fdt_addresses(output));
}
console_command_result_t console_system_cache(const char *args,
    console_command_output_t output) {
  if (!console_arg_end(args)) return message(output, "Usage: cache\r\n");
  NEXT(show_cache(output));
  return finish(show_cache_registers(output));
}
console_command_result_t console_system_irq(const char *args,
    console_command_output_t output) {
  uint32_t action = 0;
  if (console_arg_command(&args, "arm")) action = IPC_SYSTEM_ARM;
  else if (console_arg_command(&args, "clear")) action = IPC_SYSTEM_CLEAR;
  else if (console_arg_command(&args, "status"))
    return finish(show_irq_request_status(output));
  else if (!console_arg_end(args))
    return message(output, "Usage: irq [arm|clear|status]\r\n");
  if (action) {
    NEXT(show_irq_request(output, action));
    return finish(show_irq_request_status(output));
  }
  NEXT(show_irq(output));
  for (uint32_t i = 0; i < 2; i++) {
    display_t d = show_irq_record(output, i);
    if (d == DISPLAY_OUTPUT_ERROR) return COMMAND_OUTPUT_ERROR;
    // An unobserved regime is unavailable; the other may have evidence.
    if (d == DISPLAY_STOP) {
      // Do not retry a denied operation or query another restricted record.
      return COMMAND_CONTINUE;
    }
  }
  return COMMAND_CONTINUE;
}
console_command_result_t console_system_el0ctx(const char *args,
    console_command_output_t output) {
  if (!console_arg_word(&args, "status"))
    return message(output, "Usage: el0ctx status [0|1]\r\n");
  uint32_t first = 0, last = 2;
  if (!console_arg_end(args)) {
    if (!console_arg_u32(&args, &first) || first >= 2 || !console_arg_end(args))
      return message(output, "Usage: el0ctx status [0|1]\r\n");
    last = first + 1;
  }
  for (uint32_t id = first; id < last; id++) {
    uint64_t instance = 0;
    NEXT(show_context(output, id, 0, &instance));
    if (!instance) continue;
    // Each detail call pins the identity just observed. No native frame IPC.
    display_t d = show_context_mapping(output, id, instance);
    if (d == DISPLAY_OUTPUT_ERROR) return COMMAND_OUTPUT_ERROR;
    if (d == DISPLAY_STOP) continue;
    d = show_context_fault(output, id, instance);
    if (d == DISPLAY_OUTPUT_ERROR) return COMMAND_OUTPUT_ERROR;
    if (d == DISPLAY_STOP) return COMMAND_CONTINUE;
    d = show_context_timeout(output, id, instance);
    if (d == DISPLAY_OUTPUT_ERROR) return COMMAND_OUTPUT_ERROR;
    if (d == DISPLAY_STOP) return COMMAND_CONTINUE;
    d = show_context_diagnostic(output, id, instance);
    if (d == DISPLAY_OUTPUT_ERROR) return COMMAND_OUTPUT_ERROR;
    if (d == DISPLAY_STOP) return COMMAND_CONTINUE;
  }
  return COMMAND_CONTINUE;
}
console_command_result_t console_system_terminal(const char *args,
    console_command_output_t output) {
  if (!console_arg_end(args) && !console_arg_command(&args, "status"))
    return message(output, "Usage: terminal [status]\r\n");
  NEXT(show_terminal(output));
  return finish(show_terminal_owner(output));
}
console_command_result_t console_system_kmap(const char *args,
    console_command_output_t output) {
  if (console_arg_word(&args, "audit")) {
    if (console_arg_command(&args, "start")) return finish(show_audit_control(output, IPC_SYSTEM_START));
    if (console_arg_command(&args, "stop")) return finish(show_audit_control(output, IPC_SYSTEM_STOP));
    if (console_arg_end(args) || console_arg_command(&args, "status")) {
      if (!text(output, "Global audits; IPC observation contributes activity.\r\n"))
        return COMMAND_OUTPUT_ERROR;
      return finish(show_audit(output));
    }
    return message(output, "Usage: kmap audit [status|start|stop]\r\n");
  }
  if (!console_arg_end(args)) return message(output, "Usage: kmap [audit [status|start|stop]]\r\n");
  NEXT(show_mapping(output));
  NEXT(show_application_layout(output));
  NEXT(show_mapping_registers(output));
  for (uint32_t i = 0; i < 4; i++) NEXT(show_application_region(output, i));
  orgos_system_application_region_result_t end = orgos_system_get_application_region(4);
  if (end.call.status || end.result != IPC_SYSTEM_END)
    return finish(unavailable(output, end.call, end.result));
  return COMMAND_CONTINUE;
}
static console_command_result_t set_msi_mode(bool enabled,
    console_command_output_t output) {
  orgos_system_msi_set_result_t r = orgos_system_set_msi_mode(enabled);
  if (r.call.status == SYSCALL_EACCES)
    return message(output, "MSI configuration permission denied.\r\n");
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return finish(unavailable(output, r.call, r.result));
  static const char *const names[] = {
    "enabled", "disabled: disarming verified", "already disabled: no new verification",
    "rejected", "configuration failed", "uncertain: disarming not verified"
  };
  if (!formatted(output, "MSI request %s: %s.\r\n"
      "  Mode enabled: %s; faulted: %s; disarm failed: %s; USB available: %s\r\n"
      "  Retained fault stage: %llu; owner operation: %llu us (UART excluded)\r\n", enabled ? "ON" : "OFF",
      names[r.info.outcome], r.info.enabled ? "Yes" : "No",
      r.info.faulted ? "Yes" : "No", r.info.disarm_failed ? "Yes" : "No",
      r.info.usb_available ? "Yes" : "No", (unsigned long long)r.info.fault_stage, (unsigned long long)r.info.owner_us))
    return COMMAND_OUTPUT_ERROR;
  return COMMAND_CONTINUE;
}

console_command_result_t console_system_pci(const char *args,
    console_command_output_t output) {
  if (console_arg_command(&args, "dma")) {
    if (!text(output, "OrgOS programmed inbound DMA; firmware description is separate.\r\n"))
      return COMMAND_OUTPUT_ERROR;
    return finish(show_pci_dma(output));
  }
  if (console_arg_command(&args, "interrupts")) {
    NEXT(show_pci_interrupts(output));
    return finish(show_pci_interrupt_registers(output));
  }
  if (console_arg_word(&args, "msi")) {
    if (console_arg_command(&args, "irq")) {
      NEXT(show_msi_irq(output));
      return finish(show_msi_irq_registers(output));
    }
    if (console_arg_word(&args, "mode")) {
      if (console_arg_command(&args, "on")) return set_msi_mode(true, output);
      if (console_arg_command(&args, "off")) return set_msi_mode(false, output);
      if (!console_arg_end(args))
        return message(output, "Usage: pci msi mode [on|off]\r\n");
      NEXT(show_msi_mode(output)); NEXT(show_msi_timing(output));
      NEXT(show_event_dispatch(output)); NEXT(show_event_latency(output));
      NEXT(show_msi_rearm(output));
      return finish(show_msi_mode_registers(output));
    }
    if (console_arg_end(args)) return finish(show_msi_host(output));
    return message(output, "Usage: pci msi [irq|mode [on|off]]\r\n");
  }
  if (!console_arg_end(args)) return message(output, "Usage: pci [dma|interrupts|msi [irq|mode]]\r\n");
  NEXT(show_pci(output));
  return finish(show_pci_registers(output));
}
