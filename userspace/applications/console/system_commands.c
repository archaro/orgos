#include "system_commands.h"
#include "memory_commands.h"
#include "presentation.h"
#include "args.h"
#include <orgos/system.h>

// Share repeated field suffixes within the fixed application constant budget.
static bool number(console_command_output_t output,const char *label,
    unsigned long long value) {
  return formatted(output,"  %s: %llu\r\n",label,value);
}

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
    "EXITED", "FAULTED", "SYSCALL", "INTERRUPTED", "QUARANTINED", "STAGED", "BLOCKED"};
  return n < sizeof(names)/sizeof(names[0]) ? names[n] : "invalid";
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
  if (!number(output,"total size",
          (unsigned long long)r.info.total_size)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"version",
          (unsigned long long)r.info.version)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"compatible version",
          (unsigned long long)r.info.compatible_version)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"structure offset",
          (unsigned long long)r.info.structure_offset)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"strings offset",
          (unsigned long long)r.info.strings_offset)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"reservations offset",
          (unsigned long long)r.info.reservations_offset)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"structure size",
          (unsigned long long)r.info.structure_size)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"strings size",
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
  if (!number(output,"child cells",
          (unsigned long long)r->info.child_cells)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"parent cells",
          (unsigned long long)r->info.parent_cells)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"size cells",
          (unsigned long long)r->info.size_cells)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"dma count",
          (unsigned long long)r->info.dma_count)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"scb count",
          (unsigned long long)r->info.scb_count)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  decoded: %s\r\n",
          r->info.decoded ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"decoded bytes",
          (unsigned long long)r->info.decoded_bytes)) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_fdt_dma_cell(console_command_output_t output, uint32_t index) {
  orgos_system_fdt_dma_cell_result_t r = orgos_system_get_fdt_dma_cell(index);
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Fdt dma cell (cached firmware):\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"index",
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
  if (!number(output,"bytes",
          (unsigned long long)r.info.bytes)) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_cache(console_command_output_t output) {
  orgos_system_cache_result_t r = orgos_system_get_cache();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Cache:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"data line bytes",
          (unsigned long long)r.info.data_line)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"instruction line bytes",
          (unsigned long long)r.info.instruction_line)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  data enabled: %s\r\n",
          r.info.data_enabled ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  instruction enabled: %s\r\n",
          r.info.instruction_enabled ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  idc: %s\r\n",
          r.info.idc ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  dic: %s\r\n",
          r.info.dic ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"l1 instruction policy",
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
  if (!number(output,"handled",
          (unsigned long long)r.info.handled)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"uart overruns",
          (unsigned long long)r.info.uart_overruns)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"uart discards",
          (unsigned long long)r.info.uart_discards)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  watchdog ready: %s\r\n",
          r.info.watchdog_ready ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.watchdog_ready) && !number(output,"frequency",
          (unsigned long long)r.info.frequency)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.watchdog_ready) && !number(output,"budget ticks",
          (unsigned long long)r.info.budget_ticks)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"arms",
          (unsigned long long)r.info.arms)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"returns",
          (unsigned long long)r.info.returns)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"timeouts",
          (unsigned long long)r.info.timeouts)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"stale irqs",
          (unsigned long long)r.info.stale_irqs)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"max return ticks",
          (unsigned long long)r.info.max_return_ticks)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"max arm ticks",
          (unsigned long long)r.info.max_arm_ticks)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"max disarm ticks",
          (unsigned long long)r.info.max_disarm_ticks)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output,"  Quantum/fatal ticks %llu/%llu; preemptions %llu; max return %llu ticks\r\n",
      (unsigned long long)r.info.quantum_ticks,(unsigned long long)r.info.fatal_diagnostic_ticks,
      (unsigned long long)r.info.preemptions,
      (unsigned long long)r.info.max_preemption_return_ticks)) return DISPLAY_OUTPUT_ERROR;
  if (!r.info.watchdog_ready && !text(output, "  Watchdog configuration: unavailable.\r\n"))
    return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_execution_evidence(console_command_output_t output,
    uint64_t kind, uint64_t index, uint64_t instance,
    uint64_t entry, uint64_t token) {
  orgos_system_evidence_result_t r=orgos_system_get_evidence(
      (orgos_system_evidence_t){.kind=kind,.index=index,.instance=instance,
        .entry=entry,.token=token});
  if (r.call.status || r.result!=IPC_SYSTEM_AVAILABLE)
    return unavailable(output,r.call,r.result);
  uint64_t flags=r.info.words[EVIDENCE_FLAGS];
  if (!formatted(output,
      "  captured owner/slot/instance/entry: %llu/%llu/%llu/%llu\r\n",
      (unsigned long long)r.info.words[EVIDENCE_OWNER],
      (unsigned long long)r.info.words[EVIDENCE_SLOT],
      (unsigned long long)r.info.instance,
      (unsigned long long)r.info.entry)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output,
      "  capture/stack/continuation/final: %u/%u/%u/%u\r\n",
      !!(flags&EVIDENCE_CAPTURED),!!(flags&EVIDENCE_STACK_VALID),
      !!(flags&EVIDENCE_CONTINUATION_VALID),!!(flags&EVIDENCE_FINALIZED)))
    return DISPLAY_OUTPUT_ERROR;
  if (flags&EVIDENCE_IMAGE_AVAILABLE) {
    if (!formatted(output,"  image digest (LE words): %016llx %016llx %016llx %016llx\r\n",
        (unsigned long long)r.info.words[EVIDENCE_IMAGE],
        (unsigned long long)r.info.words[EVIDENCE_IMAGE+1],
        (unsigned long long)r.info.words[EVIDENCE_IMAGE+2],
        (unsigned long long)r.info.words[EVIDENCE_IMAGE+3]))
      return DISPLAY_OUTPUT_ERROR;
  }
  if (flags&EVIDENCE_EXPECTED) {
    if (!formatted(output,"  expected instruction PA: %016llx\r\n",
        (unsigned long long)r.info.words[EVIDENCE_EXPECTED_PA]))
      return DISPLAY_OUTPUT_ERROR;
  } else if (!text(output,"  expected instruction PA: unavailable\r\n"))
    return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output,"  inspected/valid instruction: %u/%u\r\n",
      !!(flags&EVIDENCE_INSPECTED),!!(flags&EVIDENCE_INSTRUCTION_VALID)))
    return DISPLAY_OUTPUT_ERROR;
  if (flags&EVIDENCE_INSPECTED) {
    if (!formatted(output,"  inspected PA (kind follows): %016llx\r\n",
        (unsigned long long)r.info.words[EVIDENCE_ACTUAL_PA]))
      return DISPLAY_OUTPUT_ERROR;
    orgos_system_evidence_t query=r.info; query.page=1;
    r=orgos_system_get_evidence(query);
    if (r.call.status || r.result!=IPC_SYSTEM_AVAILABLE)
      return unavailable(output,r.call,r.result);
    if (!formatted(output,"  descriptor/kind: %016llx/%llu\r\n",
        (unsigned long long)r.info.words[EVIDENCE_LEAF-25],
        (unsigned long long)(r.info.words[EVIDENCE_DESCRIPTOR_FLAGS-25]&3U)))
      return DISPLAY_OUTPUT_ERROR;
  }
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
  if (!number(output,"entry",
          (unsigned long long)r.info.entry)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  handler: 0x%016llx\r\n",
          (unsigned long long)r.info.handler)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.mapping_valid & 1U) && !formatted(output, "  handler pa: 0x%016llx\r\n",
          (unsigned long long)r.info.handler_pa)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  handler sp: 0x%016llx\r\n",
          (unsigned long long)r.info.handler_sp)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.mapping_valid & 2U) && !formatted(output, "  stack pa: 0x%016llx\r\n",
          (unsigned long long)r.info.stack_pa)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  interrupted pc: 0x%016llx\r\n",
          (unsigned long long)r.info.interrupted_pc)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.mapping_valid & 4U) && !formatted(output, "  interrupted pa: 0x%016llx\r\n",
          (unsigned long long)r.info.interrupted_pa)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  interrupted sp: 0x%016llx\r\n",
          (unsigned long long)r.info.interrupted_sp)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  interrupted pstate: 0x%016llx\r\n",
          (unsigned long long)r.info.interrupted_pstate)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"count before",
          (unsigned long long)r.info.count_before)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"count after",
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
  return show_execution_evidence(output,IPC_EVIDENCE_IRQ,index,
      r.info.process_instance,r.info.execution_entry,r.info.sequence);
}

static display_t show_irq_request(console_command_output_t output, uint32_t action) {
  orgos_system_irq_request_result_t r = orgos_system_request_irq(action);
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Irq request:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  outcome: %s\r\n",
          control_outcome(r.info.outcome))) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"action",
          (unsigned long long)r.info.action)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"serial",
          (unsigned long long)r.info.serial)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"reason",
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
  if (!number(output,"action",
          (unsigned long long)r.info.action)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"serial",
          (unsigned long long)r.info.serial)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"reason",
          (unsigned long long)r.info.reason)) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_context(console_command_output_t output,
    orgos_system_process_result_t r) {
  if (!text(output, "Process:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"id",
          (unsigned long long)r.info.id)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"instance",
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
  if (!number(output,"resumptions",
          (unsigned long long)r.info.resumptions)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"yields",
          (unsigned long long)r.info.yields)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"wait kind",r.info.wait_kind) ||
      !number(output,"flags",r.info.wait_events) ||
      !number(output,"blocks",r.info.wait_blocks)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.wait_events & SYSCALL_WAIT_DEADLINE) &&
      !number(output,"deadline",(unsigned long long)r.info.wait_deadline)) return DISPLAY_OUTPUT_ERROR;
  static const char *const policies[]={"ORDINARY","SUPERVISED","FATAL DIAGNOSTIC"};
  if (!formatted(output,"  Policy %s; preemptions %llu; ticks/remaining %llu/%llu; timeouts %llu\r\n",policies[r.info.policy],
      (unsigned long long)r.info.preemptions,(unsigned long long)r.info.execution_ticks,
      (unsigned long long)r.info.remaining_ticks,(unsigned long long)r.info.timeouts))
    return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output,"  execution result: 0x%016llx\r\n  kernel failures: 0x%016llx\r\n",
      (unsigned long long)r.info.result,(unsigned long long)r.info.kernel_failures))
    return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  live application: %s\r\n",
          r.info.live_application ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_context_mapping(console_command_output_t output, uint32_t id, uint64_t instance) {
  orgos_system_process_mapping_result_t r = orgos_system_get_process_mapping(id, instance);
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Process mapping (retained evidence):\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output,"  process backing: %s%s\r\n",
      r.info.space_allocated ? "allocated" : "none",
      r.info.space_corrupt ? ", quarantined" : "")) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"id",
          (unsigned long long)r.info.id)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"instance",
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
  orgos_system_process_fault_result_t r = orgos_system_get_process_fault(id, instance);
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Process fault (retained evidence):\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"id",
          (unsigned long long)r.info.id)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"instance",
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
  return show_execution_evidence(output,IPC_EVIDENCE_FAULT,id,instance,
      r.info.entry,0);
}

static display_t show_context_timeout(console_command_output_t output, uint32_t id, uint64_t instance) {
  orgos_system_process_timeout_result_t r = orgos_system_get_process_timeout(id, instance);
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Process timeout (retained evidence):\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"id",
          (unsigned long long)r.info.id)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"instance",
          (unsigned long long)r.info.instance)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  pc: 0x%016llx\r\n",
          (unsigned long long)r.info.pc)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  sp: 0x%016llx\r\n",
          (unsigned long long)r.info.sp)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  pstate: 0x%016llx\r\n",
          (unsigned long long)r.info.pstate)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"entry",
          (unsigned long long)r.info.entry)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"started",
          (unsigned long long)r.info.started)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"deadline",
          (unsigned long long)r.info.deadline)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"irq at",
          (unsigned long long)r.info.irq_at)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output,"  stop/vector: %llu/%llu\r\n",
      (unsigned long long)r.info.ended_at,(unsigned long long)r.info.vector)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"continued at",
          (unsigned long long)r.info.continued_at)) return DISPLAY_OUTPUT_ERROR;
  return show_execution_evidence(output,IPC_EVIDENCE_TIMEOUT,id,instance,
      r.info.entry,0);
}

static display_t show_context_diagnostic(console_command_output_t output, uint32_t id, uint64_t instance) {
  orgos_system_process_diagnostic_result_t r = orgos_system_get_process_diagnostic(id, instance);
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!r.info.applicable)
    return text(output, "Calculation diagnostic: not applicable\r\n") ?
        DISPLAY_OK : DISPLAY_OUTPUT_ERROR;
  if (!text(output, "Process diagnostic (retained evidence):\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"id",
          (unsigned long long)r.info.id)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"instance",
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
  if (!number(output,"transitions",
          (unsigned long long)r.info.transitions)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"uart overruns",
          (unsigned long long)r.info.uart_overruns)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"uart discards",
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
  if (!number(output,"context id",
          (unsigned long long)r.info.context_id)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"instance",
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
  if (!number(output,"physical bits",
          (unsigned long long)r.info.physical_bits)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  granule 4k: %s\r\n",
          r.info.granule_4k ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"image capacity",
          (unsigned long long)r.info.image_capacity)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"image bytes",
          (unsigned long long)r.info.image_bytes)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"protected bytes",
          (unsigned long long)r.info.protected_bytes)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"table capacity",
          (unsigned long long)r.info.table_capacity)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"table count",
          (unsigned long long)r.info.table_count)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"kernel stack bytes",
          (unsigned long long)r.info.kernel_stack_bytes)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"contexts",
          (unsigned long long)r.info.contexts)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"user window bytes",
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
  if (!text(output, "Calling process image layout:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"application selector",r.info.application_selector))
    return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"text capacity",
          (unsigned long long)r.info.text_capacity)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"text occupied",
          (unsigned long long)r.info.text_occupied)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"text mapped",
          (unsigned long long)r.info.text_mapped)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"text copy",
          (unsigned long long)r.info.text_copy)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"constants capacity",
          (unsigned long long)r.info.constants_capacity)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"constants occupied",
          (unsigned long long)r.info.constants_occupied)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"constants mapped",
          (unsigned long long)r.info.constants_mapped)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"constants copy",
          (unsigned long long)r.info.constants_copy)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"writable capacity",
          (unsigned long long)r.info.writable_capacity)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"initialized bytes",
          (unsigned long long)r.info.initialized_bytes)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"bss bytes",
          (unsigned long long)r.info.bss_bytes)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"writable mapped",
          (unsigned long long)r.info.writable_mapped)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"writable copy",
          (unsigned long long)r.info.writable_copy)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"stack capacity",
          (unsigned long long)r.info.stack_capacity)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"stack mapped",
          (unsigned long long)r.info.stack_mapped)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"stack copy",
          (unsigned long long)r.info.stack_copy)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"payload bytes",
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
  if (!text(output, "Calling process image region:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"application selector",r.info.application_selector))
    return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"index",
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
  if ((index == IPC_SYSTEM_REGION_WRITABLE) && !number(output,"initialized bytes",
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
  if (!number(output,"calls",
          (unsigned long long)r.info.calls)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"failures",
          (unsigned long long)r.info.failures)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"total us",
          (unsigned long long)r.info.total_us)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"max us",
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
  if (!number(output,"calls",
          (unsigned long long)r.info.calls)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"failures",
          (unsigned long long)r.info.failures)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"total us",
          (unsigned long long)r.info.total_us)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"max us",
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
  if ((r.info.root_complex && r.info.link_up) && !number(output,"root vendor",
          (unsigned long long)r.info.root_vendor)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.root_complex && r.info.link_up) && !number(output,"root device",
          (unsigned long long)r.info.root_device)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.root_complex && r.info.link_up) && !number(output,"secondary bus",
          (unsigned long long)r.info.secondary_bus)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.root_complex && r.info.link_up) && !number(output,"subordinate bus",
          (unsigned long long)r.info.subordinate_bus)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  endpoint present: %s\r\n",
          r.info.endpoint_present ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.endpoint_present) && !number(output,"endpoint vendor",
          (unsigned long long)r.info.endpoint_vendor)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.endpoint_present) && !number(output,"endpoint device",
          (unsigned long long)r.info.endpoint_device)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.endpoint_present) && !number(output,"endpoint class",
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
  if ((r.info.configured) && !number(output,"aperture bytes",
          (unsigned long long)r.info.aperture_bytes)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.configured) && !number(output,"software limit bytes",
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
  if (!number(output,"interrupt line",
          (unsigned long long)r.info.interrupt_line)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"interrupt pin",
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
  if (!number(output,"capabilities scanned",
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
  if (!number(output,"total",
          (unsigned long long)r.info.total)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"hardware",
          (unsigned long long)r.info.hardware)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.last_time_valid) && !number(output,"last time us",
          (unsigned long long)r.info.last_time_us)) return DISPLAY_OUTPUT_ERROR;
  if (!formatted(output, "  notification valid: %s\r\n",
          r.info.notification_valid ? "Yes" : "No")) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.notification_valid) && !number(output,"irq sequence",
          (unsigned long long)r.info.irq_sequence)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.notification_valid) && !number(output,"last observed",
          (unsigned long long)r.info.last_observed)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.notification_valid) && !number(output,"notifications",
          (unsigned long long)r.info.notifications)) return DISPLAY_OUTPUT_ERROR;
  if ((r.info.notification_valid) && !number(output,"service passes",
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
  if (!number(output,"last rearmed",
          (unsigned long long)r.info.last_rearmed)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"rearms",
          (unsigned long long)r.info.rearms)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"failures",
          (unsigned long long)r.info.failures)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"fault stage",
          (unsigned long long)r.info.fault_stage)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"pending deferrals",
          (unsigned long long)r.info.pending_deferrals)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"unexpected pending",
          (unsigned long long)r.info.unexpected_pending)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"irq dispatches",
          (unsigned long long)r.info.irq_dispatches)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"catchup dispatches",
          (unsigned long long)r.info.catchup_dispatches)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"fallback dispatches",
          (unsigned long long)r.info.fallback_dispatches)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"skipped dispatches",
          (unsigned long long)r.info.skipped_dispatches)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"fallback progress",
          (unsigned long long)r.info.fallback_progress)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"fallback idle",
          (unsigned long long)r.info.fallback_idle)) return DISPLAY_OUTPUT_ERROR;
  return DISPLAY_OK;
}

static display_t show_msi_timing(console_command_output_t output) {
  orgos_system_msi_timing_result_t r = orgos_system_get_msi_timing();
  if (r.call.status || r.result != IPC_SYSTEM_AVAILABLE)
    return unavailable(output, r.call, r.result);
  if (!text(output, "Msi timing:\r\n")) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"samples",
          (unsigned long long)r.info.samples)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"total us",
          (unsigned long long)r.info.total_us)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"max us",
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
  if (!number(output,"calls",
          (unsigned long long)r.info.calls)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"idle",
          (unsigned long long)r.info.idle)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"progress",
          (unsigned long long)r.info.progress)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"errors",
          (unsigned long long)r.info.errors)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"zero us",
          (unsigned long long)r.info.zero_us)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"total us",
          (unsigned long long)r.info.total_us)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"max us",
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
  if (!number(output,"foreground events",
          (unsigned long long)r.info.foreground_events)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"synchronous events",
          (unsigned long long)r.info.synchronous_events)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"port wait events",
          (unsigned long long)r.info.port_wait_events)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"correlated events",
          (unsigned long long)r.info.correlated_events)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"uncorrelated events",
          (unsigned long long)r.info.uncorrelated_events)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"foreground samples",
          (unsigned long long)r.info.foreground_samples)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"synchronous samples",
          (unsigned long long)r.info.synchronous_samples)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"port wait samples",
          (unsigned long long)r.info.port_wait_samples)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"latency total us",
          (unsigned long long)r.info.latency_total_us)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"latency max us",
          (unsigned long long)r.info.latency_max_us)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"foreground latency us",
          (unsigned long long)r.info.foreground_latency_us)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"synchronous latency us",
          (unsigned long long)r.info.synchronous_latency_us)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"port wait latency us",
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
  if (!number(output,"iman pending",
          (unsigned long long)r.info.iman_pending)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"ehb busy",
          (unsigned long long)r.info.ehb_busy)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"both clear",
          (unsigned long long)r.info.both_clear)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"state failures",
          (unsigned long long)r.info.state_failures)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"post checks",
          (unsigned long long)r.info.post_checks)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"post idle",
          (unsigned long long)r.info.post_idle)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"post progress",
          (unsigned long long)r.info.post_progress)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"post failures",
          (unsigned long long)r.info.post_failures)) return DISPLAY_OUTPUT_ERROR;
  if (!number(output,"post irq changes",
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
static const char *application_name(uint64_t selector) {
  return selector==1 ? "console" : selector==2 ? "diagnostic" : "unavailable";
}
static bool image_identity(console_command_output_t output,const unsigned char *image) {
  if (!text(output,"  image: ")) return false;
  for (unsigned int n=0;n<32;n++) if (!formatted(output,"%02x",image[n])) return false;
  return text(output,"\r\n");
}
console_command_result_t console_system_process(const char *args,
    console_command_output_t output) {
  bool list=console_arg_command(&args,"list");
  uint32_t slot=0;
  if (!list && (!console_arg_word(&args,"status") ||
      !console_arg_u32(&args,&slot) || !console_arg_end(args)))
    return message(output,"Usage: process list | status <slot>\r\n");
  orgos_system_process_table_result_t table=orgos_system_get_process_table();
  if (table.call.status || table.result!=IPC_SYSTEM_AVAILABLE)
    return finish(unavailable(output,table.call,table.result));
  if (slot>=table.capacity)
    return message(output,"Process slot outside configured capacity.\r\n");
  if (list && !formatted(output,"Processes: capacity %llu occupied %llu available %llu\r\n",
      (unsigned long long)table.capacity,(unsigned long long)table.occupied,
      (unsigned long long)table.available)) return COMMAND_OUTPUT_ERROR;
  uint32_t end=list ? (uint32_t)table.capacity : slot+1;
  for (;slot<end;slot++) {
    orgos_system_process_slot_result_t found=orgos_system_get_process_slot(slot);
    if (!found.call.status && found.result==IPC_SYSTEM_ABSENT) {
      if (!list) return message(output,"Process slot EMPTY (no instance).\r\n");
      continue;
    }
    if (found.call.status || found.result!=IPC_SYSTEM_AVAILABLE)
      return finish(unavailable(output,found.call,found.result));
    if (!found.instance) {
      if (!formatted(output,"  slot %u QUARANTINED: allocated backing; no admitted instance.\r\n",slot))
        return COMMAND_OUTPUT_ERROR;
      continue;
    }
    // Pin this reference for the entire inspection, including evidence pages.
    uint64_t instance=found.instance;
    orgos_system_process_result_t r=orgos_system_get_process(slot,instance);
    if (r.call.status || r.result!=IPC_SYSTEM_AVAILABLE)
      return finish(unavailable(output,r.call,r.result));
    if (list) {
      if (!formatted(output,"  slot %u instance %llu %s %s %s %s\r\n",slot,
          (unsigned long long)instance,application_name(r.info.application_selector),
          execution_state(r.info.state),lifetime_name(r.info.lifetime),
          reclamation(r.info.reclamation))) return COMMAND_OUTPUT_ERROR;
      continue;
    }
    NEXT(show_context(output,r));
    if (!formatted(output,"  application: %s\r\n  address-space ownership: %s; backing %s%s\r\n",
        application_name(r.info.application_selector),
        r.info.association_available ? "available" : "unavailable",
        r.info.space_allocated ? "allocated" : "none",
        r.info.space_corrupt ? ", quarantined" : "")) return COMMAND_OUTPUT_ERROR;
    if (r.info.association_available && !image_identity(output,r.info.image))
      return COMMAND_OUTPUT_ERROR;
    // Mapping absence does not suppress independently retained exception data.
#define DETAIL(call) do { display_t d=(call); \
    if (d==DISPLAY_STOP || d==DISPLAY_OUTPUT_ERROR) return finish(d); } while (0)
    if (r.info.association_available) DETAIL(show_context_mapping(output,slot,instance));
    DETAIL(show_context_fault(output,slot,instance));
    DETAIL(show_context_timeout(output,slot,instance));
    DETAIL(show_context_diagnostic(output,slot,instance));
#undef DETAIL
  }
  if (list) {
    orgos_system_process_slot_result_t end_record=orgos_system_get_process_slot(end);
    if (end_record.call.status || end_record.result!=IPC_SYSTEM_END)
      return finish(unavailable(output,end_record.call,end_record.result));
  }
  return COMMAND_CONTINUE;
}
console_command_result_t console_system_application(const char *args,
    console_command_output_t output) {
  bool list=console_arg_command(&args,"list");
  const char *name=NULL;
  if (!list) {
    if (!console_arg_word(&args,"status"))
      return message(output,"Usage: application list | status <name>\r\n");
    if (console_arg_command(&args,"console")) name="console";
    else if (console_arg_command(&args,"diagnostic")) name="diagnostic";
    else return message(output,"Application name unavailable; use application list.\r\n");
  }
  orgos_system_catalogue_result_t table=orgos_system_get_catalogue();
  if (table.call.status || table.result!=IPC_SYSTEM_AVAILABLE)
    return finish(unavailable(output,table.call,table.result));
  bool found=false;
  uint64_t selectors=0;
  for (uint32_t n=0;n<table.count;n++) {
    orgos_system_application_result_t r=orgos_system_get_application(n);
    if (r.call.status || r.result!=IPC_SYSTEM_AVAILABLE)
      return finish(unavailable(output,r.call,r.result));
    if ((selectors & (1U<<r.info.selector)) ||
        r.info.boot_selected!=(table.boot_selector==r.info.selector))
      return message(output,"Malformed catalogue association.\r\n");
    selectors|=1U<<r.info.selector;
    if (!list && (name[0]=='c' ? r.info.selector!=1 : r.info.selector!=2)) continue;
    found=true;
    if (!formatted(output,"Application %s selector %llu boot-selected %s\r\n",
        r.info.name,(unsigned long long)r.info.selector,r.info.boot_selected ? "Yes" : "No"))
      return COMMAND_OUTPUT_ERROR;
    if (list) continue;
    if (!image_identity(output,r.info.image)) return COMMAND_OUTPUT_ERROR;
#define FIELD(member) if (!number(output,#member,r.info.member)) return COMMAND_OUTPUT_ERROR
    FIELD(entry); FIELD(payload_bytes); FIELD(text_start); FIELD(text_bytes);
    FIELD(text_mapped); FIELD(constants_start); FIELD(constants_bytes);
    FIELD(constants_mapped); FIELD(data_start); FIELD(data_bytes);
    FIELD(bss_start); FIELD(bss_bytes); FIELD(writable_start);
    FIELD(writable_bytes); FIELD(stack_start); FIELD(stack_bytes);
#undef FIELD
  }
  orgos_system_application_result_t end=orgos_system_get_application((uint32_t)table.count);
  if (end.call.status || end.result!=IPC_SYSTEM_END)
    return finish(unavailable(output,end.call,end.result));
  if (table.boot_selector && !(selectors & (1U<<table.boot_selector)))
    return message(output,"Configured boot image unavailable.\r\n");
  if (!found && !list) return message(output,"Application is not embedded.\r\n");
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

static const char *supervisor_phase(uint64_t n) {
  static const char *const names[]={"DISABLED","ADMISSION","HANDOVER",
    "RUNNING","RECLAMATION","PACING","DEGRADED"};
  return n<7 ? names[n] : "UNKNOWN";
}
static const char *supervisor_outcome(uint64_t n) {
  static const char *const names[]={"NONE","COMPLETED","RESTART","NONZERO",
    "FAULT","WATCHDOG","TRUSTED TERMINATION","EXECUTION FAILED",
    "IDENTITY LOST","BOOTSTRAP FAILED"};
  return n<10 ? names[n] : "UNKNOWN";
}
static console_command_result_t supervisor_status(console_command_output_t out) {
  orgos_system_supervisor_result_t r = orgos_system_get_supervisor();
  if (r.call.status || r.call.bad_reply || r.result != IPC_SYSTEM_AVAILABLE)
    return message(out,"Supervisor unavailable.\r\n");
  const orgos_system_supervisor_t *s=&r.info;
  return formatted(out,"Console supervisor: %s; degraded reason %llu; auto %llu\r\n"
      "  Context %llu instance %llu; grants required/assigned 0x%llx/0x%llx\r\n"
      "  Attempts %llu replacements %llu terminations %llu; unexpected %llu (window %llu), short chain %llu\r\n"
      "  Reclamation %llu terminal %llu; previous instance %llu outcome %s exit valid %llu status %d\r\n",
      supervisor_phase(s->phase),(unsigned long long)s->degraded,
      (unsigned long long)s->automatic,
      (unsigned long long)s->context,(unsigned long long)s->instance,
      (unsigned long long)s->required_grants,(unsigned long long)s->assigned_grants,
      (unsigned long long)s->attempts,(unsigned long long)s->replacements,
      (unsigned long long)s->terminations,(unsigned long long)s->unexpected_total,
      (unsigned long long)s->unexpected_window,(unsigned long long)s->short_chain,
      (unsigned long long)s->reclamation,(unsigned long long)s->terminal,
      (unsigned long long)s->previous_instance,supervisor_outcome(s->previous_outcome),
      (unsigned long long)s->previous_exit_valid,(int)s->previous_exit_status) ?
      COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
}
static console_command_result_t supervisor_previous(console_command_output_t out) {
  orgos_system_supervisor_result_t status=orgos_system_get_supervisor();
  if (status.call.status || status.call.bad_reply ||
      status.result != IPC_SYSTEM_AVAILABLE)
    return finish(unavailable(out,status.call,status.result));
  if (!status.info.previous_outcome)
    return message(out,"No previous supervisor outcome.\r\n");
  uint64_t instance=status.info.previous_instance;
  orgos_system_supervisor_previous_result_t r=
      orgos_system_get_supervisor_previous(instance);
  if (r.call.status || r.call.bad_reply || r.result != IPC_SYSTEM_AVAILABLE)
    return message(out,"Previous supervisor outcome changed or unavailable.\r\n");
  if (!formatted(out,"Previous console %llu instance %llu: %s, termination %llu, completion %llu\r\n"
      "  Exit valid %llu status %d; reclamation %llu terminal %llu; launch %llu\r\n"
      "  Admitted/run/ended us %llu/%llu/%llu; fault %llu watchdog %llu\r\n",
      (unsigned long long)r.info.context,(unsigned long long)instance,
      supervisor_outcome(r.info.outcome),(unsigned long long)r.info.termination,
      (unsigned long long)r.info.completion,(unsigned long long)r.info.exit_valid,
      (int)r.info.exit_status,(unsigned long long)r.info.reclamation,
      (unsigned long long)r.info.terminal,(unsigned long long)r.info.launch_result,
      (unsigned long long)r.info.admitted_at,(unsigned long long)r.info.running_at,
      (unsigned long long)r.info.ended_at,(unsigned long long)r.info.fault_valid,
      (unsigned long long)r.info.timeout_valid)) return COMMAND_OUTPUT_ERROR;
  if (r.info.fault_valid) {
    display_t detail=show_execution_evidence(out,
        IPC_EVIDENCE_PREVIOUS_FAULT,r.info.context,instance,0,0);
    if (detail!=DISPLAY_OK) return finish(detail);
    orgos_system_supervisor_fault_result_t f=orgos_system_get_supervisor_fault(instance);
    if (f.call.status || f.call.bad_reply || f.result != IPC_SYSTEM_AVAILABLE)
      return message(out,"Retained fault detail unavailable or restricted.\r\n");
    if (!formatted(out,"  Fault vector %llu PC 0x%llx SP 0x%llx ESR 0x%llx PSTATE 0x%llx FAR valid %llu value 0x%llx\r\n",
        (unsigned long long)f.info.vector,(unsigned long long)f.info.pc,
        (unsigned long long)f.info.sp,(unsigned long long)f.info.esr,
        (unsigned long long)f.info.spsr,(unsigned long long)f.info.far_valid,
        (unsigned long long)f.info.far)) return COMMAND_OUTPUT_ERROR;
  }
  if (r.info.timeout_valid) {
    display_t detail=show_execution_evidence(out,
        IPC_EVIDENCE_PREVIOUS_TIMEOUT,r.info.context,instance,0,0);
    if (detail!=DISPLAY_OK) return finish(detail);
    orgos_system_supervisor_timeout_result_t t=orgos_system_get_supervisor_timeout(instance);
    if (t.call.status || t.call.bad_reply || t.result != IPC_SYSTEM_AVAILABLE)
      return message(out,"Retained watchdog detail unavailable or restricted.\r\n");
    if (!formatted(out,"  Watchdog PC 0x%llx SP 0x%llx PSTATE 0x%llx; entry %llu vector %llu ticks start/deadline/stop/IRQ/return %llu/%llu/%llu/%llu/%llu\r\n",
        (unsigned long long)t.info.pc,(unsigned long long)t.info.sp,
        (unsigned long long)t.info.spsr,(unsigned long long)t.info.entry,(unsigned long long)t.info.vector,
        (unsigned long long)t.info.started,(unsigned long long)t.info.deadline,
        (unsigned long long)t.info.ended_at,(unsigned long long)t.info.irq_at,(unsigned long long)t.info.continued_at))
      return COMMAND_OUTPUT_ERROR;
  }
  return COMMAND_CONTINUE;
}
console_command_result_t console_system_supervisor(const char *args,
    console_command_output_t out) {
  if (console_arg_end(args) || console_arg_command(&args,"status"))
    return supervisor_status(out);
  if (console_arg_command(&args,"previous")) return supervisor_previous(out);
  return message(out,"Usage: supervisor [status|previous]\r\n");
}
