#include <orgos/system.h>
#include <string.h>
#include <orgos/ipc.h>

static uint64_t get64(const unsigned char *p) {
  uint64_t n = 0;
  for (unsigned int i = 0; i < 8; i++) n |= (uint64_t)p[i] << (8U*i);
  return n;
}
static void put32(unsigned char *p, uint32_t n) {
  for (unsigned int i = 0; i < 4; i++) p[i] = n >> (8U*i);
}
static void put64(unsigned char *p, uint64_t n) {
  for (unsigned int i = 0; i < 8; i++) p[i] = n >> (8U*i);
}
static bool zero(const unsigned char *p, size_t n) {
  for (size_t i = 0; i < n; i++) if (p[i]) return false;
  return true;
}
static orgos_system_call_t bad(void) {
  return (orgos_system_call_t){SYSCALL_EINVAL, true};
}
static orgos_system_call_t checked(orgos_ipc_result_t r, size_t n) {
  if (r.status > SYSCALL_OK || r.status < SYSCALL_ENOBUFS ||
      (r.status && r.length) || (!r.status && r.length != n)) return bad();
  return (orgos_system_call_t){r.status, false};
}

orgos_system_fdt_info_result_t orgos_system_get_fdt_info(void) {
  unsigned char reply[IPC_SYSTEM_FDT_INFO_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_FDT_INFO, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_fdt_info_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_fdt_info_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.total_size = get64(reply + 8);
  r.info.version = get64(reply + 16);
  r.info.compatible_version = get64(reply + 24);
  r.info.structure_offset = get64(reply + 32);
  r.info.strings_offset = get64(reply + 40);
  r.info.reservations_offset = get64(reply + 48);
  r.info.structure_size = get64(reply + 56);
  r.info.strings_size = get64(reply + 64);
  if (r.info.total_size > UINT32_MAX ||
      r.info.version > UINT32_MAX ||
      r.info.compatible_version > UINT32_MAX ||
      r.info.structure_offset > UINT32_MAX ||
      r.info.strings_offset > UINT32_MAX ||
      r.info.reservations_offset > UINT32_MAX ||
      r.info.structure_size > UINT32_MAX ||
      r.info.strings_size > UINT32_MAX)
    return (orgos_system_fdt_info_result_t){.call = bad()};
  if (!r.info.total_size ||
      r.info.structure_offset > r.info.total_size ||
      r.info.structure_size > r.info.total_size - r.info.structure_offset ||
      r.info.strings_offset > r.info.total_size ||
      r.info.strings_size > r.info.total_size - r.info.strings_offset ||
      r.info.reservations_offset > r.info.total_size)
    return (orgos_system_fdt_info_result_t){.call = bad()};
  return r;
}

orgos_system_fdt_addresses_result_t orgos_system_get_fdt_addresses(void) {
  unsigned char reply[IPC_SYSTEM_FDT_ADDRESSES_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_FDT_ADDRESSES, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_fdt_addresses_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_fdt_addresses_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.original_pa = get64(reply + 8);
  r.info.copy_pa = get64(reply + 16);
  r.info.copy_va = get64(reply + 24);
  return r;
}

orgos_system_fdt_dma_result_t orgos_system_get_fdt_dma(void) {
  unsigned char reply[IPC_SYSTEM_FDT_DMA_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_FDT_DMA, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_fdt_dma_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_fdt_dma_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.child_cells = get64(reply + 8);
  r.info.parent_cells = get64(reply + 16);
  r.info.size_cells = get64(reply + 24);
  r.info.dma_count = get64(reply + 32);
  r.info.scb_count = get64(reply + 40);
  r.info.decoded = get64(reply + 48);
  r.info.decoded_bytes = get64(reply + 56);
  if (r.info.child_cells > UINT32_MAX ||
      r.info.parent_cells > UINT32_MAX ||
      r.info.size_cells > UINT32_MAX ||
      r.info.dma_count > 32U ||
      r.info.scb_count > 8U ||
      r.info.decoded > 1U)
    return (orgos_system_fdt_dma_result_t){.call = bad()};
  if ((!r.info.decoded && r.info.decoded_bytes) ||
      (r.info.decoded && !r.info.decoded_bytes))
    return (orgos_system_fdt_dma_result_t){.call = bad()};
  return r;
}

orgos_system_fdt_dma_cell_result_t orgos_system_get_fdt_dma_cell(uint32_t index) {
  unsigned char reply[IPC_SYSTEM_FDT_DMA_CELL_SIZE];
  unsigned char request[8] = {0};
  put32(request, index);
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_FDT_DMA_CELL, request, sizeof(request), reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_fdt_dma_cell_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_END ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_fdt_dma_cell_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.index = get64(reply + 8);
  r.info.kind = get64(reply + 16);
  r.info.value = get64(reply + 24);
  if (r.info.index > 40U ||
      r.info.kind > 1U ||
      r.info.value > UINT32_MAX ||
      r.info.index != index)
    return (orgos_system_fdt_dma_cell_result_t){.call = bad()};
  return r;
}

orgos_system_fdt_dma_decoded_result_t orgos_system_get_fdt_dma_decoded(void) {
  unsigned char reply[IPC_SYSTEM_FDT_DMA_DECODED_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_FDT_DMA_DECODED, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_fdt_dma_decoded_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_fdt_dma_decoded_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.space_code = get64(reply + 8);
  r.info.bus_base = get64(reply + 16);
  r.info.cpu_base = get64(reply + 24);
  r.info.bytes = get64(reply + 32);
  if (r.info.space_code > UINT32_MAX)
    return (orgos_system_fdt_dma_decoded_result_t){.call = bad()};
  return r;
}

orgos_system_cache_result_t orgos_system_get_cache(void) {
  unsigned char reply[IPC_SYSTEM_CACHE_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_CACHE, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_cache_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_cache_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.data_line = get64(reply + 8);
  r.info.instruction_line = get64(reply + 16);
  r.info.data_enabled = get64(reply + 24);
  r.info.instruction_enabled = get64(reply + 32);
  r.info.idc = get64(reply + 40);
  r.info.dic = get64(reply + 48);
  r.info.l1_instruction_policy = get64(reply + 56);
  if (r.info.data_line > 32768U ||
      r.info.instruction_line > 32768U ||
      r.info.data_enabled > 1U ||
      r.info.instruction_enabled > 1U ||
      r.info.idc > 1U ||
      r.info.dic > 1U ||
      r.info.l1_instruction_policy > 3U)
    return (orgos_system_cache_result_t){.call = bad()};
  if (r.info.data_line < 4 || (r.info.data_line & (r.info.data_line - 1)) ||
      r.info.instruction_line < 4 ||
      (r.info.instruction_line & (r.info.instruction_line - 1)))
    return (orgos_system_cache_result_t){.call = bad()};
  return r;
}

orgos_system_cache_registers_result_t orgos_system_get_cache_registers(void) {
  unsigned char reply[IPC_SYSTEM_CACHE_REGISTERS_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_CACHE_REGISTERS, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_cache_registers_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_cache_registers_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.ctr = get64(reply + 8);
  r.info.sctlr = get64(reply + 16);
  return r;
}

orgos_system_irq_result_t orgos_system_get_irq(void) {
  unsigned char reply[IPC_SYSTEM_IRQ_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_IRQ, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_irq_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_irq_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.handled = get64(reply + 8);
  r.info.uart_overruns = get64(reply + 16);
  r.info.uart_discards = get64(reply + 24);
  r.info.watchdog_ready = get64(reply + 32);
  r.info.frequency = get64(reply + 40);
  r.info.budget_ticks = get64(reply + 48);
  r.info.arms = get64(reply + 56);
  r.info.returns = get64(reply + 64);
  r.info.timeouts = get64(reply + 72);
  r.info.stale_irqs = get64(reply + 80);
  r.info.max_return_ticks = get64(reply + 88);
  r.info.max_arm_ticks = get64(reply + 96);
  r.info.max_disarm_ticks = get64(reply + 104);
  r.info.quantum_ticks=get64(reply+112); r.info.preemptions=get64(reply+120);
  r.info.max_preemption_return_ticks=get64(reply+128);
  r.info.fatal_diagnostic_ticks=get64(reply+136);
  if (r.info.uart_overruns > UINT32_MAX ||
      r.info.uart_discards > UINT32_MAX ||
      r.info.watchdog_ready > 1U)
    return (orgos_system_irq_result_t){.call = bad()};
  return r;
}

orgos_system_irq_record_result_t orgos_system_get_irq_record(uint32_t index) {
  unsigned char reply[IPC_SYSTEM_IRQ_RECORD_SIZE];
  unsigned char request[8] = {0};
  put32(request, index);
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_IRQ_RECORD, request, sizeof(request), reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_irq_record_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || (state > IPC_SYSTEM_ABSENT || state == IPC_SYSTEM_STALE) ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_irq_record_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.path = get64(reply + 8);
  r.info.observed = get64(reply + 16);
  r.info.complete = get64(reply + 24);
  r.info.verified = get64(reply + 32);
  r.info.source = get64(reply + 40);
  r.info.redirected = get64(reply + 48);
  r.info.entry = get64(reply + 56);
  r.info.handler = get64(reply + 64);
  r.info.handler_pa = get64(reply + 72);
  r.info.handler_sp = get64(reply + 80);
  r.info.stack_pa = get64(reply + 88);
  r.info.interrupted_pc = get64(reply + 96);
  r.info.interrupted_pa = get64(reply + 104);
  r.info.interrupted_sp = get64(reply + 112);
  r.info.interrupted_pstate = get64(reply + 120);
  r.info.count_before = get64(reply + 128);
  r.info.count_after = get64(reply + 136);
  r.info.vbar = get64(reply + 144);
  r.info.ttbr0 = get64(reply + 152);
  r.info.ttbr1 = get64(reply + 160);
  r.info.continuation_pc = get64(reply + 168);
  r.info.continuation_sp = get64(reply + 176);
  r.info.continuation_pstate = get64(reply + 184);
  r.info.returned_ttbr0 = get64(reply + 192);
  r.info.owner = get64(reply + 200);
  r.info.process_slot = get64(reply + 208);
  r.info.process_instance = get64(reply + 216);
  r.info.execution_entry = get64(reply + 224);
  r.info.sequence = get64(reply + 232);
  r.info.mapping_valid = get64(reply + 240);
  if (r.info.owner > 3U || r.info.mapping_valid > 7U ||
      r.info.process_slot > UINT32_MAX || !r.info.sequence ||
      (r.info.owner == 2 &&
       (!r.info.process_instance || !r.info.execution_entry)) ||
      r.info.path > 1U ||
      r.info.observed > 1U ||
      r.info.complete > 1U ||
      r.info.verified > 1U ||
      r.info.source > UINT32_MAX ||
      r.info.redirected > 1U ||
      r.info.path != index)
    return (orgos_system_irq_record_result_t){.call = bad()};
  return r;
}

orgos_system_irq_request_result_t orgos_system_request_irq(uint32_t action) {
  unsigned char reply[IPC_SYSTEM_IRQ_REQUEST_SIZE];
  unsigned char request[8] = {0};
  put32(request, action);
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_IRQ_REQUEST, request, sizeof(request), reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_irq_request_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_irq_request_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.outcome = get64(reply + 8);
  r.info.action = get64(reply + 16);
  r.info.serial = get64(reply + 24);
  r.info.reason = get64(reply + 32);
  if (r.info.outcome > 5U ||
      r.info.action > 2U ||
      r.info.reason > 3U)
    return (orgos_system_irq_request_result_t){.call = bad()};
  if ((r.info.outcome == IPC_SYSTEM_CONTROL_PENDING &&
       (!r.info.serial || !r.info.action || r.info.reason)))
    return (orgos_system_irq_request_result_t){.call = bad()};
  return r;
}

orgos_system_irq_request_status_result_t orgos_system_get_irq_request_status(void) {
  unsigned char reply[IPC_SYSTEM_IRQ_REQUEST_STATUS_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_IRQ_REQUEST_STATUS, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_irq_request_status_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_irq_request_status_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.outcome = get64(reply + 8);
  r.info.action = get64(reply + 16);
  r.info.serial = get64(reply + 24);
  r.info.reason = get64(reply + 32);
  if (r.info.outcome > 5U ||
      r.info.action > 2U ||
      r.info.reason > 3U)
    return (orgos_system_irq_request_status_result_t){.call = bad()};
  if ((!r.info.outcome && (r.info.action || r.info.serial || r.info.reason)) ||
      (r.info.outcome == IPC_SYSTEM_CONTROL_PENDING &&
       (!r.info.serial || !r.info.action || r.info.reason)))
    return (orgos_system_irq_request_status_result_t){.call = bad()};
  return r;
}

orgos_system_process_result_t orgos_system_get_process(uint32_t id, uint64_t instance) {
  unsigned char reply[IPC_SYSTEM_PROCESS_SIZE];
  unsigned char request[16] = {0};
  put32(request, id);
  put64(request + 8, instance);
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_PROCESS, request, sizeof(request), reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_process_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || (state > IPC_SYSTEM_STALE || state == IPC_SYSTEM_END) ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_process_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.id = get64(reply + 8);
  r.info.instance = get64(reply + 16);
  r.info.state = get64(reply + 24);
  r.info.workload = get64(reply + 32);
  r.info.lifetime = get64(reply + 40);
  r.info.reclamation = get64(reply + 48);
  r.info.termination = get64(reply + 56);
  r.info.completion = get64(reply + 64);
  r.info.exit_status = get64(reply + 72);
  r.info.resumptions = get64(reply + 80);
  r.info.yields = get64(reply + 88);
  r.info.live_application = get64(reply + 96);
  r.info.application_selector=get64(reply+104);
  r.info.association_available=get64(reply+112);
  r.info.space_allocated=get64(reply+120);
  r.info.space_corrupt=get64(reply+128);
  r.info.space_ok=get64(reply+136);
  r.info.kernel_failures=get64(reply+144);
  r.info.result=get64(reply+152);
  memcpy(r.info.image,reply+160,32);
  r.info.policy=get64(reply+192); r.info.preemptions=get64(reply+200);
  r.info.execution_ticks=get64(reply+208); r.info.remaining_ticks=get64(reply+216);
  r.info.timeouts=get64(reply+224);
  r.info.wait_kind=get64(reply+232)&UINT32_MAX; r.info.wait_events=get64(reply+232)>>32;
  r.info.wait_deadline=get64(reply+240); r.info.wait_blocks=get64(reply+248);
  if (r.info.wait_kind>IPC_SYSTEM_WAIT_EVENTS ||
      (r.info.wait_events & ~SYSCALL_WAIT_SELECTION) ||
      (!(r.info.wait_events & SYSCALL_WAIT_DEADLINE) && r.info.wait_deadline) ||
      (r.info.wait_kind==IPC_SYSTEM_WAIT_DEADLINE && r.info.wait_events!=SYSCALL_WAIT_DEADLINE) ||
      (r.info.state==IPC_SYSTEM_PROCESS_BLOCKED ?
       (!r.info.wait_kind || !r.info.wait_events || !r.info.wait_blocks ||
        r.info.workload!=IPC_SYSTEM_WORKLOAD_APPLICATION ||
        r.info.lifetime!=IPC_SYSTEM_LIFETIME_LIVE || !r.info.live_application ||
        r.info.termination || r.info.completion || !r.info.resumptions) :
       (r.info.wait_kind || r.info.wait_events || r.info.wait_deadline)))
    return (orgos_system_process_result_t){.call=bad()};
  if (r.info.policy>IPC_SYSTEM_POLICY_FATAL_DIAGNOSTIC ||
      r.info.preemptions>r.info.resumptions || r.info.timeouts>1 ||
      (r.info.policy==IPC_SYSTEM_POLICY_ORDINARY && r.info.remaining_ticks))
    return (orgos_system_process_result_t){.call=bad()};
  if (r.info.association_available>1 || r.info.space_allocated>1 ||
      r.info.space_corrupt>1 || r.info.space_ok>1 ||
      (r.info.association_available ?
       (r.info.application_selector<1 || r.info.application_selector>2 ||
        !r.info.space_allocated || r.info.space_corrupt) :
       (r.info.application_selector || !zero(r.info.image,32))))
    return (orgos_system_process_result_t){.call=bad()};
  if (r.info.id > UINT32_MAX ||
      r.info.state > IPC_SYSTEM_PROCESS_BLOCKED ||
      r.info.workload > 2U ||
      r.info.lifetime > 2U ||
      r.info.reclamation > 3U ||
      r.info.termination > 4U ||
      r.info.completion > 2U ||
      r.info.exit_status > UINT32_MAX ||
      r.info.live_application > 1U ||
      r.info.id != id ||
      (!instance || r.info.instance != instance))
    return (orgos_system_process_result_t){.call = bad()};
  if (r.info.state == IPC_SYSTEM_PROCESS_EMPTY || !r.info.workload || !r.info.lifetime ||
      (r.info.state != IPC_SYSTEM_PROCESS_EMPTY && !r.info.instance) ||
      (r.info.completion != IPC_SYSTEM_COMPLETION_APPLICATION_EXIT && r.info.exit_status))
    return (orgos_system_process_result_t){.call = bad()};
  if (r.info.state == IPC_SYSTEM_PROCESS_STAGED &&
      (r.info.workload != IPC_SYSTEM_WORKLOAD_APPLICATION ||
       r.info.lifetime != IPC_SYSTEM_LIFETIME_LIVE || r.info.termination ||
       r.info.completion || r.info.resumptions || r.info.yields))
    return (orgos_system_process_result_t){.call = bad()};
  return r;
}

orgos_system_process_mapping_result_t orgos_system_get_process_mapping(uint32_t id, uint64_t instance) {
  unsigned char reply[IPC_SYSTEM_PROCESS_MAPPING_SIZE];
  unsigned char request[16] = {0};
  put32(request, id);
  put64(request + 8, instance);
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_PROCESS_MAPPING, request, sizeof(request), reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_process_mapping_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || (state > IPC_SYSTEM_STALE || state == IPC_SYSTEM_END) ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_process_mapping_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.id = get64(reply + 8);
  r.info.instance = get64(reply + 16);
  r.info.virtual_stack = get64(reply + 24);
  r.info.physical_stack = get64(reply + 32);
  r.info.physical_data = get64(reply + 40);
  r.info.root = get64(reply + 48);
  r.info.stack_checked = get64(reply + 56);
  r.info.stack_valid = get64(reply + 64);
  r.info.read_pa = get64(reply + 72);
  r.info.write_pa = get64(reply + 80);
  r.info.space_ok = get64(reply + 88);
  r.info.entered_root = get64(reply + 96);
  r.info.trapped_root = get64(reply + 104);
  r.info.restored_root = get64(reply + 112);
  r.info.kernel_failures = get64(reply + 120);
  r.info.result = get64(reply + 128);
  r.info.expected_daif = get64(reply + 136);
  if (r.info.id > UINT32_MAX ||
      r.info.stack_checked > 1U ||
      r.info.stack_valid > 1U ||
      r.info.space_ok > 1U ||
      r.info.id != id ||
      (!instance || r.info.instance != instance))
    return (orgos_system_process_mapping_result_t){.call = bad()};
  r.info.switch_checked = get64(reply + 144);
  r.info.space_allocated=get64(reply+152);
  r.info.space_corrupt=get64(reply+160);
  if (r.info.switch_checked > 1 || r.info.space_allocated > 1 ||
      r.info.space_corrupt > 1)
    return (orgos_system_process_mapping_result_t){.call = bad()};
  if (!r.info.stack_checked && (r.info.stack_valid || r.info.read_pa || r.info.write_pa))
    return (orgos_system_process_mapping_result_t){.call = bad()};
  return r;
}

orgos_system_process_fault_result_t orgos_system_get_process_fault(uint32_t id, uint64_t instance) {
  unsigned char reply[IPC_SYSTEM_PROCESS_FAULT_SIZE];
  unsigned char request[16] = {0};
  put32(request, id);
  put64(request + 8, instance);
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_PROCESS_FAULT, request, sizeof(request), reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_process_fault_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || (state > IPC_SYSTEM_ABSENT || state == IPC_SYSTEM_END) ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_process_fault_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.id = get64(reply + 8);
  r.info.instance = get64(reply + 16);
  r.info.far_valid = get64(reply + 24);
  r.info.pc = get64(reply + 32);
  r.info.sp = get64(reply + 40);
  r.info.esr = get64(reply + 48);
  r.info.pstate = get64(reply + 56);
  r.info.far = get64(reply + 64);
  r.info.ec = get64(reply + 72);
  r.info.entry = get64(reply + 80);
  if (!r.info.entry || r.info.id > UINT32_MAX ||
      r.info.far_valid > 1U ||
      r.info.ec > 63U ||
      r.info.id != id ||
      (!instance || r.info.instance != instance))
    return (orgos_system_process_fault_result_t){.call = bad()};
  if (!r.info.far_valid && r.info.far)
    return (orgos_system_process_fault_result_t){.call = bad()};
  return r;
}

orgos_system_process_timeout_result_t orgos_system_get_process_timeout(uint32_t id, uint64_t instance) {
  unsigned char reply[IPC_SYSTEM_PROCESS_TIMEOUT_SIZE];
  unsigned char request[16] = {0};
  put32(request, id);
  put64(request + 8, instance);
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_PROCESS_TIMEOUT, request, sizeof(request), reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_process_timeout_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || (state > IPC_SYSTEM_ABSENT || state == IPC_SYSTEM_END) ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_process_timeout_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.id = get64(reply + 8);
  r.info.instance = get64(reply + 16);
  r.info.pc = get64(reply + 24);
  r.info.sp = get64(reply + 32);
  r.info.pstate = get64(reply + 40);
  r.info.entry = get64(reply + 48);
  r.info.started = get64(reply + 56);
  r.info.deadline = get64(reply + 64);
  r.info.irq_at = get64(reply + 72);
  r.info.continued_at = get64(reply + 80);
  r.info.ended_at=get64(reply+88); r.info.vector=get64(reply+96);
  if ((r.info.vector!=8 && r.info.vector!=9) || r.info.ended_at<r.info.deadline ||
      r.info.continued_at<r.info.ended_at || (r.info.vector==8 && r.info.irq_at))
    return (orgos_system_process_timeout_result_t){.call=bad()};
  if (r.info.id > UINT32_MAX ||
      r.info.id != id ||
      (!instance || r.info.instance != instance))
    return (orgos_system_process_timeout_result_t){.call = bad()};
  return r;
}

orgos_system_process_diagnostic_result_t orgos_system_get_process_diagnostic(uint32_t id, uint64_t instance) {
  unsigned char reply[IPC_SYSTEM_PROCESS_DIAGNOSTIC_SIZE];
  unsigned char request[16] = {0};
  put32(request, id);
  put64(request + 8, instance);
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_PROCESS_DIAGNOSTIC, request, sizeof(request), reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_process_diagnostic_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || (state > IPC_SYSTEM_STALE || state == IPC_SYSTEM_END) ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_process_diagnostic_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.id = get64(reply + 8);
  r.info.instance = get64(reply + 16);
  r.info.applicable = get64(reply + 24);
  r.info.context_failures = get64(reply + 32);
  r.info.stack_ok = get64(reply + 40);
  r.info.passed = get64(reply + 48);
  r.info.fault_test = get64(reply + 56);
  r.info.fault_passed = get64(reply + 64);
  r.info.cross_test = get64(reply + 72);
  r.info.alias_test = get64(reply + 80);
  if (r.info.id > UINT32_MAX ||
      r.info.applicable > 1U ||
      r.info.stack_ok > 1U ||
      r.info.passed > 1U ||
      r.info.fault_test > 1U ||
      r.info.fault_passed > 1U ||
      r.info.cross_test > 1U ||
      r.info.alias_test > 1U ||
      r.info.id != id ||
      (!instance || r.info.instance != instance))
    return (orgos_system_process_diagnostic_result_t){.call = bad()};
  return r;
}

orgos_system_terminal_result_t orgos_system_get_terminal(void) {
  unsigned char reply[IPC_SYSTEM_TERMINAL_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_TERMINAL, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_terminal_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_terminal_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.state = get64(reply + 8);
  r.info.associated = get64(reply + 16);
  r.info.transitions = get64(reply + 24);
  r.info.uart_overruns = get64(reply + 32);
  r.info.uart_discards = get64(reply + 40);
  if (r.info.state > 3U ||
      r.info.associated > 1U ||
      r.info.uart_overruns > UINT32_MAX ||
      r.info.uart_discards > UINT32_MAX)
    return (orgos_system_terminal_result_t){.call = bad()};
  return r;
}

orgos_system_terminal_owner_result_t orgos_system_get_terminal_owner(void) {
  unsigned char reply[IPC_SYSTEM_TERMINAL_OWNER_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_TERMINAL_OWNER, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_terminal_owner_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_terminal_owner_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.state = get64(reply + 8);
  r.info.context_id = get64(reply + 16);
  r.info.instance = get64(reply + 24);
  r.info.reclamation = get64(reply + 32);
  r.info.transitions = get64(reply + 40);
  if (r.info.state > 3U ||
      r.info.context_id > UINT32_MAX ||
      r.info.reclamation > 3U)
    return (orgos_system_terminal_owner_result_t){.call = bad()};
  return r;
}

orgos_system_mapping_result_t orgos_system_get_mapping(void) {
  unsigned char reply[IPC_SYSTEM_MAPPING_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_MAPPING, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_mapping_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_mapping_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.enabled = get64(reply + 8);
  r.info.physical_bits = get64(reply + 16);
  r.info.granule_4k = get64(reply + 24);
  r.info.image_capacity = get64(reply + 32);
  r.info.image_bytes = get64(reply + 40);
  r.info.protected_bytes = get64(reply + 48);
  r.info.table_capacity = get64(reply + 56);
  r.info.table_count = get64(reply + 64);
  r.info.kernel_stack_bytes = get64(reply + 72);
  r.info.contexts = get64(reply + 80);
  r.info.user_window_bytes = get64(reply + 88);
  if (r.info.enabled > 1U ||
      r.info.physical_bits > 64U ||
      r.info.granule_4k > 1U ||
      r.info.table_capacity > UINT32_MAX ||
      r.info.table_count > UINT32_MAX ||
      (!r.info.contexts || r.info.contexts > UINT32_MAX))
    return (orgos_system_mapping_result_t){.call = bad()};
  r.info.kernel_valid = get64(reply + 96);
  if (r.info.kernel_valid > 1)
    return (orgos_system_mapping_result_t){.call = bad()};
  return r;
}

orgos_system_mapping_registers_result_t orgos_system_get_mapping_registers(void) {
  unsigned char reply[IPC_SYSTEM_MAPPING_REGISTERS_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_MAPPING_REGISTERS, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_mapping_registers_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_mapping_registers_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.sctlr = get64(reply + 8);
  r.info.tcr = get64(reply + 16);
  r.info.mair = get64(reply + 24);
  r.info.ttbr0 = get64(reply + 32);
  r.info.ttbr1 = get64(reply + 40);
  r.info.vbar = get64(reply + 48);
  r.info.image_base = get64(reply + 56);
  r.info.image_end = get64(reply + 64);
  r.info.stack_base = get64(reply + 72);
  r.info.stack_top = get64(reply + 80);
  r.info.foreground_pc = get64(reply + 88);
  r.info.foreground_sp = get64(reply + 96);
  r.info.foreground_pc_valid = get64(reply + 104);
  if (r.info.foreground_pc_valid > 1)
    return (orgos_system_mapping_registers_result_t){.call = bad()};
  r.info.foreground_pc_pa = get64(reply + 112);
  r.info.foreground_stack_valid = get64(reply + 120);
  if (r.info.foreground_stack_valid > 1)
    return (orgos_system_mapping_registers_result_t){.call = bad()};
  r.info.foreground_stack_pa = get64(reply + 128);
  if ((!r.info.foreground_pc_valid && r.info.foreground_pc_pa) ||
      (!r.info.foreground_stack_valid && r.info.foreground_stack_pa))
    return (orgos_system_mapping_registers_result_t){.call = bad()};
  return r;
}

orgos_system_application_layout_result_t orgos_system_get_application_layout(void) {
  unsigned char reply[IPC_SYSTEM_APPLICATION_LAYOUT_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_APPLICATION_LAYOUT, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_application_layout_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_application_layout_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.text_capacity = get64(reply + 8);
  r.info.text_occupied = get64(reply + 16);
  r.info.text_mapped = get64(reply + 24);
  r.info.text_copy = get64(reply + 32);
  r.info.constants_capacity = get64(reply + 40);
  r.info.constants_occupied = get64(reply + 48);
  r.info.constants_mapped = get64(reply + 56);
  r.info.constants_copy = get64(reply + 64);
  r.info.writable_capacity = get64(reply + 72);
  r.info.initialized_bytes = get64(reply + 80);
  r.info.bss_bytes = get64(reply + 88);
  r.info.writable_mapped = get64(reply + 96);
  r.info.writable_copy = get64(reply + 104);
  r.info.stack_capacity = get64(reply + 112);
  r.info.stack_mapped = get64(reply + 120);
  r.info.stack_copy = get64(reply + 128);
  r.info.payload_bytes = get64(reply + 136);
  r.info.stack_occupied_known = get64(reply + 144);
  r.info.application_selector=get64(reply+152);
  memcpy(r.info.image_identity,reply+160,32);
  if (r.info.application_selector<1 || r.info.application_selector>2)
    return (orgos_system_application_layout_result_t){.call=bad()};
  if (r.info.stack_occupied_known > 1U)
    return (orgos_system_application_layout_result_t){.call = bad()};
  if (r.info.text_copy || r.info.text_occupied > r.info.text_mapped ||
      r.info.text_mapped > r.info.text_capacity ||
      r.info.constants_copy != r.info.constants_occupied ||
      r.info.constants_occupied > r.info.constants_mapped ||
      r.info.constants_mapped > r.info.constants_capacity ||
      r.info.initialized_bytes > r.info.writable_capacity ||
      r.info.bss_bytes > r.info.writable_capacity - r.info.initialized_bytes ||
      r.info.writable_mapped != r.info.writable_capacity ||
      r.info.writable_copy != r.info.writable_capacity ||
      r.info.stack_mapped != r.info.stack_capacity ||
      r.info.stack_copy != r.info.stack_capacity || r.info.stack_occupied_known)
    return (orgos_system_application_layout_result_t){.call = bad()};
  return r;
}

orgos_system_application_region_result_t orgos_system_get_application_region(uint32_t index) {
  unsigned char reply[IPC_SYSTEM_APPLICATION_REGION_SIZE];
  unsigned char request[8] = {0};
  put32(request, index);
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_APPLICATION_REGION, request, sizeof(request), reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_application_region_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_END ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_application_region_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.index = get64(reply + 8);
  r.info.capacity_start = get64(reply + 16);
  r.info.capacity_end = get64(reply + 24);
  r.info.occupied_start = get64(reply + 32);
  r.info.occupied_end = get64(reply + 40);
  r.info.mapped_start = get64(reply + 48);
  r.info.mapped_end = get64(reply + 56);
  r.info.copy_start = get64(reply + 64);
  r.info.copy_end = get64(reply + 72);
  r.info.initialized_bytes = get64(reply + 80);
  r.info.bss_start = get64(reply + 88);
  r.info.bss_end = get64(reply + 96);
  r.info.occupied_known = get64(reply + 104);
  r.info.application_selector=get64(reply+112);
  memcpy(r.info.image_identity,reply+120,32);
  if (r.info.application_selector<1 || r.info.application_selector>2)
    return (orgos_system_application_region_result_t){.call=bad()};
  if (r.info.index > 4U ||
      r.info.occupied_known > 1U ||
      r.info.index != index)
    return (orgos_system_application_region_result_t){.call = bad()};
  if (r.info.capacity_start > r.info.capacity_end ||
      r.info.mapped_start != r.info.capacity_start ||
      r.info.mapped_end < r.info.mapped_start ||
      r.info.mapped_end > r.info.capacity_end ||
      r.info.occupied_start != r.info.capacity_start ||
      r.info.occupied_end < r.info.occupied_start ||
      r.info.occupied_end > r.info.mapped_end ||
      r.info.copy_end < r.info.copy_start ||
      (index == IPC_SYSTEM_REGION_TEXT && (r.info.copy_start || r.info.copy_end)) ||
      (index != IPC_SYSTEM_REGION_TEXT &&
       (r.info.copy_start != r.info.capacity_start ||
        r.info.copy_end > r.info.mapped_end)) ||
      (r.info.occupied_known != (index != IPC_SYSTEM_REGION_STACK)))
    return (orgos_system_application_region_result_t){.call = bad()};
  return r;
}

orgos_system_audit_result_t orgos_system_get_audit(void) {
  unsigned char reply[IPC_SYSTEM_AUDIT_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_AUDIT, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_audit_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_audit_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.active = get64(reply + 8);
  r.info.calls = get64(reply + 16);
  r.info.failures = get64(reply + 24);
  r.info.total_us = get64(reply + 32);
  r.info.max_us = get64(reply + 40);
  if (r.info.active > 1U)
    return (orgos_system_audit_result_t){.call = bad()};
  return r;
}

orgos_system_audit_control_result_t orgos_system_set_audit_control(uint32_t action) {
  unsigned char reply[IPC_SYSTEM_AUDIT_CONTROL_SIZE];
  unsigned char request[8] = {0};
  put32(request, action);
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_AUDIT_CONTROL, request, sizeof(request), reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_audit_control_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_audit_control_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.active = get64(reply + 8);
  r.info.calls = get64(reply + 16);
  r.info.failures = get64(reply + 24);
  r.info.total_us = get64(reply + 32);
  r.info.max_us = get64(reply + 40);
  if (r.info.active > 1U)
    return (orgos_system_audit_control_result_t){.call = bad()};
  return r;
}

orgos_system_pci_result_t orgos_system_get_pci(void) {
  unsigned char reply[IPC_SYSTEM_PCI_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_PCI, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_pci_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_pci_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.root_complex = get64(reply + 8);
  r.info.link_up = get64(reply + 16);
  r.info.root_vendor = get64(reply + 24);
  r.info.root_device = get64(reply + 32);
  r.info.secondary_bus = get64(reply + 40);
  r.info.subordinate_bus = get64(reply + 48);
  r.info.endpoint_present = get64(reply + 56);
  r.info.endpoint_vendor = get64(reply + 64);
  r.info.endpoint_device = get64(reply + 72);
  r.info.endpoint_class = get64(reply + 80);
  r.info.xhci_ready = get64(reply + 88);
  r.info.usb_available = get64(reply + 96);
  if (r.info.root_complex > 1U ||
      r.info.link_up > 1U ||
      r.info.root_vendor > 65535U ||
      r.info.root_device > 65535U ||
      r.info.secondary_bus > 255U ||
      r.info.subordinate_bus > 255U ||
      r.info.endpoint_present > 1U ||
      r.info.endpoint_vendor > 65535U ||
      r.info.endpoint_device > 65535U ||
      r.info.endpoint_class > 16777215U ||
      r.info.xhci_ready > 1U ||
      r.info.usb_available > 1U)
    return (orgos_system_pci_result_t){.call = bad()};
  return r;
}

orgos_system_pci_registers_result_t orgos_system_get_pci_registers(void) {
  unsigned char reply[IPC_SYSTEM_PCI_REGISTERS_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_PCI_REGISTERS, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_pci_registers_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_pci_registers_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.status = get64(reply + 8);
  r.info.revision = get64(reply + 16);
  r.info.bar0 = get64(reply + 24);
  r.info.bar1 = get64(reply + 32);
  if (r.info.status > UINT32_MAX ||
      r.info.revision > UINT32_MAX ||
      r.info.bar0 > UINT32_MAX ||
      r.info.bar1 > UINT32_MAX)
    return (orgos_system_pci_registers_result_t){.call = bad()};
  r.info.bars_valid = get64(reply + 40);
  if (r.info.bars_valid > 1)
    return (orgos_system_pci_registers_result_t){.call = bad()};
  if (!r.info.bars_valid && (r.info.bar0 || r.info.bar1))
    return (orgos_system_pci_registers_result_t){.call = bad()};
  return r;
}

orgos_system_pci_dma_result_t orgos_system_get_pci_dma(void) {
  unsigned char reply[IPC_SYSTEM_PCI_DMA_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_PCI_DMA, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_pci_dma_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_pci_dma_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.misc_control = get64(reply + 8);
  r.info.bar2_low = get64(reply + 16);
  r.info.bar2_high = get64(reply + 24);
  r.info.bar3_low = get64(reply + 32);
  r.info.endian_control = get64(reply + 40);
  r.info.bar1_low = get64(reply + 48);
  r.info.bar1_high = get64(reply + 56);
  r.info.configured = get64(reply + 64);
  r.info.bus_base = get64(reply + 72);
  r.info.cpu_base = get64(reply + 80);
  r.info.aperture_bytes = get64(reply + 88);
  r.info.software_limit_bytes = get64(reply + 96);
  if (r.info.misc_control > UINT32_MAX ||
      r.info.bar2_low > UINT32_MAX ||
      r.info.bar2_high > UINT32_MAX ||
      r.info.bar3_low > UINT32_MAX ||
      r.info.endian_control > UINT32_MAX ||
      r.info.bar1_low > UINT32_MAX ||
      r.info.bar1_high > UINT32_MAX ||
      r.info.configured > 1U)
    return (orgos_system_pci_dma_result_t){.call = bad()};
  if (!r.info.configured && (r.info.bus_base || r.info.cpu_base ||
        r.info.aperture_bytes || r.info.software_limit_bytes))
    return (orgos_system_pci_dma_result_t){.call = bad()};
  return r;
}

orgos_system_pci_interrupts_result_t orgos_system_get_pci_interrupts(void) {
  unsigned char reply[IPC_SYSTEM_PCI_INTERRUPTS_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_PCI_INTERRUPTS, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_pci_interrupts_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_pci_interrupts_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.interrupt_line = get64(reply + 8);
  r.info.interrupt_pin = get64(reply + 16);
  r.info.capabilities = get64(reply + 24);
  r.info.msi_present = get64(reply + 32);
  r.info.msi_enabled = get64(reply + 40);
  r.info.msi_64bit = get64(reply + 48);
  r.info.msix_present = get64(reply + 56);
  r.info.msix_enabled = get64(reply + 64);
  r.info.msix_masked = get64(reply + 72);
  r.info.capabilities_scanned = get64(reply + 80);
  if (r.info.interrupt_line > 255U ||
      r.info.interrupt_pin > 255U ||
      r.info.capabilities > 1U ||
      r.info.msi_present > 1U ||
      r.info.msi_enabled > 1U ||
      r.info.msi_64bit > 1U ||
      r.info.msix_present > 1U ||
      r.info.msix_enabled > 1U ||
      r.info.msix_masked > 1U ||
      r.info.capabilities_scanned > 48U)
    return (orgos_system_pci_interrupts_result_t){.call = bad()};
  return r;
}

orgos_system_pci_interrupt_registers_result_t orgos_system_get_pci_interrupt_registers(void) {
  unsigned char reply[IPC_SYSTEM_PCI_INTERRUPT_REGISTERS_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_PCI_INTERRUPT_REGISTERS, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_pci_interrupt_registers_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_pci_interrupt_registers_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.msi_offset = get64(reply + 8);
  r.info.msix_offset = get64(reply + 16);
  r.info.msi_control = get64(reply + 24);
  r.info.msix_control = get64(reply + 32);
  if (r.info.msi_offset > 255U ||
      r.info.msix_offset > 255U ||
      r.info.msi_control > 65535U ||
      r.info.msix_control > 65535U)
    return (orgos_system_pci_interrupt_registers_result_t){.call = bad()};
  return r;
}

orgos_system_msi_host_result_t orgos_system_get_msi_host(void) {
  unsigned char reply[IPC_SYSTEM_MSI_HOST_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_MSI_HOST, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_msi_host_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_msi_host_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.revision = get64(reply + 8);
  r.info.target_low = get64(reply + 16);
  r.info.target_high = get64(reply + 24);
  r.info.data_config = get64(reply + 32);
  r.info.pending = get64(reply + 40);
  if (r.info.revision > UINT32_MAX ||
      r.info.target_low > UINT32_MAX ||
      r.info.target_high > UINT32_MAX ||
      r.info.data_config > UINT32_MAX ||
      r.info.pending > UINT32_MAX)
    return (orgos_system_msi_host_result_t){.call = bad()};
  return r;
}

orgos_system_msi_irq_result_t orgos_system_get_msi_irq(void) {
  unsigned char reply[IPC_SYSTEM_MSI_IRQ_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_MSI_IRQ, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_msi_irq_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_msi_irq_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.total = get64(reply + 8);
  r.info.hardware = get64(reply + 16);
  r.info.last_time_us = get64(reply + 24);
  r.info.notification_valid = get64(reply + 32);
  r.info.irq_sequence = get64(reply + 40);
  r.info.last_observed = get64(reply + 48);
  r.info.notifications = get64(reply + 56);
  r.info.service_passes = get64(reply + 64);
  if (r.info.total > UINT32_MAX ||
      r.info.hardware > UINT32_MAX ||
      r.info.notification_valid > 1U ||
      r.info.irq_sequence > UINT32_MAX ||
      r.info.last_observed > UINT32_MAX ||
      r.info.notifications > UINT32_MAX ||
      r.info.service_passes > UINT32_MAX)
    return (orgos_system_msi_irq_result_t){.call = bad()};
  if (!r.info.notification_valid && (r.info.irq_sequence || r.info.last_observed ||
        r.info.notifications || r.info.service_passes))
    return (orgos_system_msi_irq_result_t){.call = bad()};
  r.info.last_time_valid = get64(reply + 72);
  if (r.info.last_time_valid > 1 || (!r.info.last_time_valid && r.info.last_time_us))
    return (orgos_system_msi_irq_result_t){.call = bad()};
  return r;
}

orgos_system_msi_irq_registers_result_t orgos_system_get_msi_irq_registers(void) {
  unsigned char reply[IPC_SYSTEM_MSI_IRQ_REGISTERS_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_MSI_IRQ_REGISTERS, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_msi_irq_registers_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_msi_irq_registers_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.last_status = get64(reply + 8);
  r.info.gic_valid = get64(reply + 16);
  r.info.enabled = get64(reply + 24);
  r.info.pending = get64(reply + 32);
  r.info.edge_triggered = get64(reply + 40);
  r.info.priority = get64(reply + 48);
  r.info.targets = get64(reply + 56);
  r.info.host_valid = get64(reply + 64);
  r.info.host_pending = get64(reply + 72);
  if (r.info.last_status > UINT32_MAX ||
      r.info.gic_valid > 1U ||
      r.info.enabled > 1U ||
      r.info.pending > 1U ||
      r.info.edge_triggered > 1U ||
      r.info.priority > 255U ||
      r.info.targets > 255U ||
      r.info.host_valid > 1U ||
      r.info.host_pending > UINT32_MAX)
    return (orgos_system_msi_irq_registers_result_t){.call = bad()};
  if ((!r.info.gic_valid && (r.info.enabled || r.info.pending ||
        r.info.edge_triggered || r.info.priority || r.info.targets)) ||
      (!r.info.host_valid && r.info.host_pending))
    return (orgos_system_msi_irq_registers_result_t){.call = bad()};
  r.info.last_status_valid = get64(reply + 80);
  if (r.info.last_status_valid > 1 || (!r.info.last_status_valid && r.info.last_status))
    return (orgos_system_msi_irq_registers_result_t){.call = bad()};
  return r;
}

orgos_system_msi_mode_result_t orgos_system_get_msi_mode(void) {
  unsigned char reply[IPC_SYSTEM_MSI_MODE_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_MSI_MODE, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_msi_mode_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_msi_mode_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.enabled = get64(reply + 8);
  r.info.faulted = get64(reply + 16);
  r.info.disarm_failed = get64(reply + 24);
  r.info.usb_available = get64(reply + 32);
  r.info.last_rearmed = get64(reply + 40);
  r.info.rearms = get64(reply + 48);
  r.info.failures = get64(reply + 56);
  r.info.fault_stage = get64(reply + 64);
  r.info.pending_deferrals = get64(reply + 72);
  r.info.unexpected_pending = get64(reply + 80);
  r.info.irq_dispatches = get64(reply + 88);
  r.info.catchup_dispatches = get64(reply + 96);
  r.info.fallback_dispatches = get64(reply + 104);
  r.info.skipped_dispatches = get64(reply + 112);
  r.info.fallback_progress = get64(reply + 120);
  r.info.fallback_idle = get64(reply + 128);
  if (r.info.enabled > 1U ||
      r.info.faulted > 1U ||
      r.info.disarm_failed > 1U ||
      r.info.usb_available > 1U ||
      r.info.last_rearmed > UINT32_MAX ||
      r.info.rearms > UINT32_MAX ||
      r.info.failures > UINT32_MAX ||
      r.info.fault_stage > UINT32_MAX ||
      r.info.pending_deferrals > UINT32_MAX ||
      r.info.unexpected_pending > UINT32_MAX ||
      r.info.irq_dispatches > UINT32_MAX ||
      r.info.catchup_dispatches > UINT32_MAX ||
      r.info.fallback_dispatches > UINT32_MAX ||
      r.info.skipped_dispatches > UINT32_MAX ||
      r.info.fallback_progress > UINT32_MAX ||
      r.info.fallback_idle > UINT32_MAX)
    return (orgos_system_msi_mode_result_t){.call = bad()};
  return r;
}

orgos_system_msi_timing_result_t orgos_system_get_msi_timing(void) {
  unsigned char reply[IPC_SYSTEM_MSI_TIMING_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_MSI_TIMING, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_msi_timing_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_msi_timing_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.samples = get64(reply + 8);
  r.info.total_us = get64(reply + 16);
  r.info.max_us = get64(reply + 24);
  if (r.info.samples > UINT32_MAX)
    return (orgos_system_msi_timing_result_t){.call = bad()};
  return r;
}

orgos_system_msi_mode_registers_result_t orgos_system_get_msi_mode_registers(void) {
  unsigned char reply[IPC_SYSTEM_MSI_MODE_REGISTERS_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_MSI_MODE_REGISTERS, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_msi_mode_registers_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_msi_mode_registers_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.fault_pending = get64(reply + 8);
  r.info.last_rearm_iman = get64(reply + 16);
  r.info.last_rearm_erdp = get64(reply + 24);
  if (r.info.fault_pending > UINT32_MAX ||
      r.info.last_rearm_iman > UINT32_MAX)
    return (orgos_system_msi_mode_registers_result_t){.call = bad()};
  r.info.fault_pending_valid = get64(reply + 32);
  r.info.rearm_valid = get64(reply + 40);
  if (r.info.fault_pending_valid > 1 || r.info.rearm_valid > 1 ||
      (!r.info.fault_pending_valid && r.info.fault_pending) ||
      (!r.info.rearm_valid && (r.info.last_rearm_iman || r.info.last_rearm_erdp)))
    return (orgos_system_msi_mode_registers_result_t){.call = bad()};
  return r;
}

orgos_system_event_dispatch_result_t orgos_system_get_event_dispatch(void) {
  unsigned char reply[IPC_SYSTEM_EVENT_DISPATCH_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_EVENT_DISPATCH, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_event_dispatch_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_event_dispatch_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.calls = get64(reply + 8);
  r.info.idle = get64(reply + 16);
  r.info.progress = get64(reply + 24);
  r.info.errors = get64(reply + 32);
  r.info.zero_us = get64(reply + 40);
  r.info.total_us = get64(reply + 48);
  r.info.max_us = get64(reply + 56);
  if (r.info.calls > UINT32_MAX ||
      r.info.idle > UINT32_MAX ||
      r.info.progress > UINT32_MAX ||
      r.info.errors > UINT32_MAX ||
      r.info.zero_us > UINT32_MAX)
    return (orgos_system_event_dispatch_result_t){.call = bad()};
  return r;
}

orgos_system_event_latency_result_t orgos_system_get_event_latency(void) {
  unsigned char reply[IPC_SYSTEM_EVENT_LATENCY_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_EVENT_LATENCY, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_event_latency_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_event_latency_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.foreground_events = get64(reply + 8);
  r.info.synchronous_events = get64(reply + 16);
  r.info.port_wait_events = get64(reply + 24);
  r.info.correlated_events = get64(reply + 32);
  r.info.uncorrelated_events = get64(reply + 40);
  r.info.foreground_samples = get64(reply + 48);
  r.info.synchronous_samples = get64(reply + 56);
  r.info.port_wait_samples = get64(reply + 64);
  r.info.latency_total_us = get64(reply + 72);
  r.info.latency_max_us = get64(reply + 80);
  r.info.foreground_latency_us = get64(reply + 88);
  r.info.synchronous_latency_us = get64(reply + 96);
  r.info.port_wait_latency_us = get64(reply + 104);
  if (r.info.foreground_events > UINT32_MAX ||
      r.info.synchronous_events > UINT32_MAX ||
      r.info.port_wait_events > UINT32_MAX ||
      r.info.correlated_events > UINT32_MAX ||
      r.info.uncorrelated_events > UINT32_MAX ||
      r.info.foreground_samples > UINT32_MAX ||
      r.info.synchronous_samples > UINT32_MAX ||
      r.info.port_wait_samples > UINT32_MAX)
    return (orgos_system_event_latency_result_t){.call = bad()};
  return r;
}

orgos_system_msi_rearm_result_t orgos_system_get_msi_rearm(void) {
  unsigned char reply[IPC_SYSTEM_MSI_REARM_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_MSI_REARM, NULL, 0, reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_msi_rearm_result_t r = {.call = call};
  if (call.status) return r;
  uint64_t header = get64(reply);
  uint32_t state = (uint32_t)header;
  if ((header >> 32) || state > IPC_SYSTEM_UNAVAILABLE ||
      (state != IPC_SYSTEM_AVAILABLE && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_msi_rearm_result_t){.call = bad()};
  r.result = state;
  if (state != IPC_SYSTEM_AVAILABLE) return r;
  r.info.iman_pending = get64(reply + 8);
  r.info.ehb_busy = get64(reply + 16);
  r.info.both_clear = get64(reply + 24);
  r.info.state_failures = get64(reply + 32);
  r.info.post_checks = get64(reply + 40);
  r.info.post_idle = get64(reply + 48);
  r.info.post_progress = get64(reply + 56);
  r.info.post_failures = get64(reply + 64);
  r.info.post_irq_changes = get64(reply + 72);
  if (r.info.iman_pending > UINT32_MAX ||
      r.info.ehb_busy > UINT32_MAX ||
      r.info.both_clear > UINT32_MAX ||
      r.info.state_failures > UINT32_MAX ||
      r.info.post_checks > UINT32_MAX ||
      r.info.post_idle > UINT32_MAX ||
      r.info.post_progress > UINT32_MAX ||
      r.info.post_failures > UINT32_MAX ||
      r.info.post_irq_changes > UINT32_MAX)
    return (orgos_system_msi_rearm_result_t){.call = bad()};
  return r;
}


orgos_system_msi_set_result_t orgos_system_set_msi_mode(bool enabled) {
  unsigned char request[8] = {0}, reply[IPC_SYSTEM_SET_MSI_MODE_SIZE];
  put32(request, enabled ? 1 : 0);
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_SET_MSI_MODE, request, sizeof(request), reply, sizeof(reply)),
      sizeof(reply));
  orgos_system_msi_set_result_t r = {.call=call};
  if (call.status)
    return r;
  uint64_t header = get64(reply);
  if (header > IPC_SYSTEM_UNAVAILABLE ||
      (header && !zero(reply + 8, sizeof(reply) - 8)))
    return (orgos_system_msi_set_result_t){.call=bad()};
  r.result = (uint32_t)header;
  if (header)
    return r;
  uint64_t values[10];
  for (unsigned int i = 0; i < 10; i++) {
    values[i] = get64(reply + 8 + i * 8);
    if (values[i] > (i == 0 ? 5U : i == 8 ? UINT32_MAX : i == 9 ? UINT64_MAX : 1U))
      return (orgos_system_msi_set_result_t){.call=bad()};
  }
  r.info.outcome = values[0];
  r.info.requested = values[1];
  r.info.mechanism_succeeded = values[2];
  r.info.enabled = values[3];
  r.info.faulted = values[4];
  r.info.disarm_failed = values[5];
  r.info.usb_available = values[6];
  r.info.was_enabled = values[7];
  r.info.fault_stage = values[8];
  r.info.owner_us = values[9];
  const orgos_system_msi_set_t *i = &r.info;
  if (i->requested != (enabled ? 1U : 0U) ||
      (i->outcome == IPC_SYSTEM_MSI_ENABLED && (!enabled || !i->enabled ||
       !i->mechanism_succeeded || i->faulted || i->disarm_failed)) ||
      (i->outcome == IPC_SYSTEM_MSI_DISABLED_VERIFIED && (enabled || i->enabled ||
       !i->mechanism_succeeded || !i->was_enabled || i->disarm_failed)) ||
      (i->outcome == IPC_SYSTEM_MSI_ALREADY_DISABLED && (enabled || i->enabled ||
       !i->mechanism_succeeded || i->was_enabled || i->disarm_failed)) ||
      (i->outcome == IPC_SYSTEM_MSI_REJECTED && (!enabled || i->mechanism_succeeded)) ||
      (i->outcome == IPC_SYSTEM_MSI_UNCERTAIN && !i->disarm_failed) ||
      (i->disarm_failed && i->outcome != IPC_SYSTEM_MSI_UNCERTAIN))
    return (orgos_system_msi_set_result_t){.call=bad()};
  return r;
}

static bool signed32(uint64_t value) {
  return value <= INT32_MAX || value >= UINT64_C(0xffffffff80000000);
}
static int32_t decode_signed32(uint64_t value) {
  return value <= INT32_MAX ? (int32_t)value :
      INT32_MIN + (int32_t)(value-UINT64_C(0xffffffff80000000));
}

orgos_system_supervisor_result_t orgos_system_get_supervisor(void) {
  unsigned char reply[IPC_SYSTEM_SUPERVISOR_SIZE];
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_SUPERVISOR, NULL,0,reply,sizeof(reply)),sizeof(reply));
  orgos_system_supervisor_result_t r = {.call=call};
  if (call.status) return r;
  uint64_t header=get64(reply);
  if (header > IPC_SYSTEM_UNAVAILABLE ||
      (header != IPC_SYSTEM_AVAILABLE && !zero(reply+8,sizeof(reply)-8)))
    return (orgos_system_supervisor_result_t){.call=bad()};
  r.result=(uint32_t)header;
  if (header != IPC_SYSTEM_AVAILABLE) return r;
  if (get64(reply+8)>1 ||
      get64(reply+16)>IPC_SYSTEM_SUPERVISOR_PHASE_DEGRADED ||
      get64(reply+24)>IPC_SYSTEM_SUPERVISOR_DEGRADED_CLOCK ||
      get64(reply+32)>UINT32_MAX ||
      get64(reply+48)>255 ||
      get64(reply+56)>255 ||
      get64(reply+96)>3 ||
      get64(reply+104)>3 ||
      get64(reply+120)>9 ||
      get64(reply+128)>1 ||
      !signed32(get64(reply+136)) ||
      get64(reply+144)>14 ||
      get64(reply+192)>3 ||
      get64(reply+200)>3)
    return (orgos_system_supervisor_result_t){.call=bad()};
  r.info.automatic=get64(reply+8);
  r.info.phase=get64(reply+16);
  r.info.degraded=get64(reply+24);
  r.info.context=get64(reply+32);
  r.info.instance=get64(reply+40);
  r.info.required_grants=get64(reply+48);
  r.info.assigned_grants=get64(reply+56);
  r.info.attempts=get64(reply+64);
  r.info.replacements=get64(reply+72);
  r.info.terminations=get64(reply+80);
  r.info.unexpected_total=get64(reply+88);
  r.info.unexpected_window=get64(reply+96);
  r.info.short_chain=get64(reply+104);
  r.info.previous_instance=get64(reply+112);
  r.info.previous_outcome=get64(reply+120);
  r.info.previous_exit_valid=get64(reply+128);
  r.info.previous_exit_status=decode_signed32(get64(reply+136));
  r.info.last_launch=get64(reply+144);
  r.info.stage_since=get64(reply+152);
  r.info.admitted_at=get64(reply+160);
  r.info.running_at=get64(reply+168);
  r.info.next_start=get64(reply+176);
  r.info.now=get64(reply+184);
  r.info.reclamation=get64(reply+192);
  r.info.terminal=get64(reply+200);
  return r;
}

orgos_system_supervisor_previous_result_t orgos_system_get_supervisor_previous(uint64_t instance) {
  unsigned char reply[IPC_SYSTEM_SUPERVISOR_PREVIOUS_SIZE];
  unsigned char request[8];
  put64(request,instance);
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_SUPERVISOR_PREVIOUS, request,sizeof(request),reply,sizeof(reply)),sizeof(reply));
  orgos_system_supervisor_previous_result_t r = {.call=call};
  if (call.status) return r;
  uint64_t header=get64(reply);
  if (header > IPC_SYSTEM_ABSENT || header == IPC_SYSTEM_END ||
      (header != IPC_SYSTEM_AVAILABLE && !zero(reply+8,sizeof(reply)-8)))
    return (orgos_system_supervisor_previous_result_t){.call=bad()};
  r.result=(uint32_t)header;
  if (header != IPC_SYSTEM_AVAILABLE) return r;
  if (get64(reply+8)>UINT32_MAX ||
      get64(reply+24)>9 ||
      get64(reply+32)>4 ||
      get64(reply+40)>2 ||
      get64(reply+48)>1 ||
      !signed32(get64(reply+56)) ||
      get64(reply+88)>3 ||
      get64(reply+96)>3 ||
      get64(reply+104)>14 ||
      get64(reply+112)>255 ||
      get64(reply+120)>255 ||
      get64(reply+128)>1 ||
      get64(reply+136)>1 ||
      get64(reply+144)>IPC_SYSTEM_PROCESS_BLOCKED ||
      get64(reply+16)!=instance)
    return (orgos_system_supervisor_previous_result_t){.call=bad()};
  r.info.context=get64(reply+8);
  r.info.instance=get64(reply+16);
  r.info.outcome=get64(reply+24);
  r.info.termination=get64(reply+32);
  r.info.completion=get64(reply+40);
  r.info.exit_valid=get64(reply+48);
  r.info.exit_status=decode_signed32(get64(reply+56));
  r.info.admitted_at=get64(reply+64);
  r.info.running_at=get64(reply+72);
  r.info.ended_at=get64(reply+80);
  r.info.reclamation=get64(reply+88);
  r.info.terminal=get64(reply+96);
  r.info.launch_result=get64(reply+104);
  r.info.required_grants=get64(reply+112);
  r.info.assigned_grants=get64(reply+120);
  r.info.fault_valid=get64(reply+128);
  r.info.timeout_valid=get64(reply+136);
  r.info.context_state=get64(reply+144);
  r.info.kernel_failures=get64(reply+152);
  return r;
}

orgos_system_supervisor_fault_result_t orgos_system_get_supervisor_fault(uint64_t instance) {
  unsigned char reply[IPC_SYSTEM_SUPERVISOR_FAULT_SIZE];
  unsigned char request[8];
  put64(request,instance);
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_SUPERVISOR_FAULT, request,sizeof(request),reply,sizeof(reply)),sizeof(reply));
  orgos_system_supervisor_fault_result_t r = {.call=call};
  if (call.status) return r;
  uint64_t header=get64(reply);
  if (header > IPC_SYSTEM_ABSENT || header == IPC_SYSTEM_END ||
      (header != IPC_SYSTEM_AVAILABLE && !zero(reply+8,sizeof(reply)-8)))
    return (orgos_system_supervisor_fault_result_t){.call=bad()};
  r.result=(uint32_t)header;
  if (header != IPC_SYSTEM_AVAILABLE) return r;
  if (get64(reply+8)>UINT32_MAX ||
      get64(reply+24)>15 ||
      get64(reply+64)>1 ||
      get64(reply+16)!=instance)
    return (orgos_system_supervisor_fault_result_t){.call=bad()};
  r.info.context=get64(reply+8);
  r.info.instance=get64(reply+16);
  r.info.vector=get64(reply+24);
  r.info.pc=get64(reply+32);
  r.info.sp=get64(reply+40);
  r.info.esr=get64(reply+48);
  r.info.spsr=get64(reply+56);
  r.info.far_valid=get64(reply+64);
  r.info.far=get64(reply+72);r.info.entry=get64(reply+80);
  if (!r.info.entry)
    return (orgos_system_supervisor_fault_result_t){.call=bad()};
  if (!r.info.far_valid && r.info.far)
    return (orgos_system_supervisor_fault_result_t){.call=bad()};
  return r;
}

orgos_system_supervisor_timeout_result_t orgos_system_get_supervisor_timeout(uint64_t instance) {
  unsigned char reply[IPC_SYSTEM_SUPERVISOR_TIMEOUT_SIZE];
  unsigned char request[8];
  put64(request,instance);
  orgos_system_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_SUPERVISOR_TIMEOUT, request,sizeof(request),reply,sizeof(reply)),sizeof(reply));
  orgos_system_supervisor_timeout_result_t r = {.call=call};
  if (call.status) return r;
  uint64_t header=get64(reply);
  if (header > IPC_SYSTEM_ABSENT || header == IPC_SYSTEM_END ||
      (header != IPC_SYSTEM_AVAILABLE && !zero(reply+8,sizeof(reply)-8)))
    return (orgos_system_supervisor_timeout_result_t){.call=bad()};
  r.result=(uint32_t)header;
  if (header != IPC_SYSTEM_AVAILABLE) return r;
  if (get64(reply+8)>UINT32_MAX ||
      get64(reply+24)>15 ||
      get64(reply+16)!=instance)
    return (orgos_system_supervisor_timeout_result_t){.call=bad()};
  r.info.context=get64(reply+8);
  r.info.instance=get64(reply+16);
  r.info.vector=get64(reply+24);
  r.info.pc=get64(reply+32);
  r.info.sp=get64(reply+40);
  r.info.spsr=get64(reply+48);
  r.info.entry=get64(reply+56);
  r.info.started=get64(reply+64);
  r.info.deadline=get64(reply+72);
  r.info.irq_at=get64(reply+80);
  r.info.continued_at=get64(reply+88);
  r.info.ended_at=get64(reply+96);
  if ((r.info.vector!=8 && r.info.vector!=9) || r.info.ended_at<r.info.deadline ||
      r.info.continued_at<r.info.ended_at || (r.info.vector==8 && r.info.irq_at))
    return (orgos_system_supervisor_timeout_result_t){.call=bad()};
  return r;
}

orgos_system_evidence_result_t orgos_system_get_evidence(
    orgos_system_evidence_t q) {
  unsigned char request[48], reply[IPC_SYSTEM_EVIDENCE_SIZE];
  put64(request,q.kind); put64(request+8,q.index);
  put64(request+16,q.instance); put64(request+24,q.entry);
  put64(request+32,q.token); put64(request+40,q.page);
  orgos_system_call_t call=checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,
      IPC_SYSTEM_EVIDENCE,request,sizeof(request),reply,sizeof(reply)),
      sizeof(reply));
  orgos_system_evidence_result_t r={.call=call};
  if (call.status) return r;
  uint64_t state=get64(reply);
  if (state>IPC_SYSTEM_ABSENT || state==IPC_SYSTEM_END ||
      (state && !zero(reply+8,sizeof(reply)-8)))
    return (orgos_system_evidence_result_t){.call=bad()};
  r.result=state;
  if (state) return r;
  r.info.kind=get64(reply+8); r.info.index=get64(reply+16);
  r.info.instance=get64(reply+24); r.info.entry=get64(reply+32);
  r.info.token=get64(reply+40); r.info.page=get64(reply+48);
  if (q.kind>IPC_EVIDENCE_PREVIOUS_TIMEOUT || q.page>=IPC_EVIDENCE_PAGES ||
      (q.kind==IPC_EVIDENCE_IRQ ? q.index>=2U : q.index>UINT32_MAX) ||
      r.info.kind!=q.kind || r.info.index!=q.index ||
      r.info.page!=q.page || (q.instance && r.info.instance!=q.instance) ||
      (q.entry && r.info.entry!=q.entry) || (q.token && r.info.token!=q.token))
    return (orgos_system_evidence_result_t){.call=bad()};
  for (unsigned int n=0; n<IPC_EVIDENCE_PAGE_WORDS; n++)
    r.info.words[n]=get64(reply+56+8*n);
  if (q.page==0 && (r.info.words[EVIDENCE_OWNER]>3 ||
      r.info.words[EVIDENCE_SLOT]>UINT32_MAX ||
      r.info.words[EVIDENCE_INSTANCE]!=r.info.instance ||
      r.info.words[EVIDENCE_ENTRY]!=r.info.entry ||
      (q.kind && (r.info.words[EVIDENCE_OWNER]!=2 ||
       r.info.words[EVIDENCE_SLOT]!=q.index)) ||
      (r.info.words[EVIDENCE_FLAGS]&~1023ULL)))
    return (orgos_system_evidence_result_t){.call=bad()};
  if (q.page==5 && r.info.words[10]>1)
    return (orgos_system_evidence_result_t){.call=bad()};
  if (q.page==5)
    for (unsigned int n=11; n<IPC_EVIDENCE_PAGE_WORDS; n++)
      if (r.info.words[n])
        return (orgos_system_evidence_result_t){.call=bad()};
  return r;
}

// These discovery operations have operation-specific result sets. Every
// non-available response has a zero payload; reserved header bits deny.
static bool discovery_header(const unsigned char *reply,size_t size,
    unsigned int allowed,uint32_t *result) {
  uint64_t header=get64(reply);
  if (header>IPC_SYSTEM_ABSENT || !(allowed & (1U<<header)) ||
      (header!=IPC_SYSTEM_AVAILABLE && !zero(reply+8,size-8))) return false;
  *result=(uint32_t)header; return true;
}
orgos_system_process_table_result_t orgos_system_get_process_table(void) {
  unsigned char reply[IPC_SYSTEM_PROCESS_TABLE_SIZE];
  orgos_system_process_table_result_t r={0};
  r.call=checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,IPC_SYSTEM_PROCESS_TABLE,
      NULL,0,reply,sizeof(reply)),sizeof(reply));
  if (r.call.status) return r;
  if (!discovery_header(reply,sizeof(reply),3,&r.result))
    return (orgos_system_process_table_result_t){.call=bad()};
  if (r.result) return r;
  r.capacity=get64(reply+8); r.occupied=get64(reply+16); r.available=get64(reply+24);
  if (!r.capacity || r.capacity>UINT32_MAX || r.occupied>r.capacity ||
      r.available!=r.capacity-r.occupied)
    return (orgos_system_process_table_result_t){.call=bad()};
  return r;
}
orgos_system_process_slot_result_t orgos_system_get_process_slot(uint32_t slot) {
  unsigned char reply[IPC_SYSTEM_PROCESS_SLOT_SIZE],request[8]={0};
  put32(request,slot);
  orgos_system_process_slot_result_t r={0};
  r.call=checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,IPC_SYSTEM_PROCESS_SLOT,
      request,sizeof(request),reply,sizeof(reply)),sizeof(reply));
  if (r.call.status) return r;
  if (!discovery_header(reply,sizeof(reply),23,&r.result))
    return (orgos_system_process_slot_result_t){.call=bad()};
  if (r.result) return r;
  r.state=get64(reply+24); r.space_allocated=get64(reply+32); r.space_corrupt=get64(reply+40);
  if (get64(reply+8)!=slot || r.state==IPC_SYSTEM_PROCESS_EMPTY ||
      r.state>IPC_SYSTEM_PROCESS_BLOCKED ||
      r.space_allocated>1 || r.space_corrupt>1 ||
      (!get64(reply+16) && (r.state!=IPC_SYSTEM_PROCESS_QUARANTINED ||
       !r.space_allocated || !r.space_corrupt)))
    return (orgos_system_process_slot_result_t){.call=bad()};
  r.slot=slot; r.instance=get64(reply+16); return r;
}
orgos_system_catalogue_result_t orgos_system_get_catalogue(void) {
  unsigned char reply[IPC_SYSTEM_CATALOGUE_SIZE];
  orgos_system_catalogue_result_t r={0};
  r.call=checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,IPC_SYSTEM_CATALOGUE,
      NULL,0,reply,sizeof(reply)),sizeof(reply));
  if (r.call.status) return r;
  if (!discovery_header(reply,sizeof(reply),3,&r.result))
    return (orgos_system_catalogue_result_t){.call=bad()};
  if (r.result) return r;
  r.count=get64(reply+8); r.capacity=get64(reply+16); r.boot_selector=get64(reply+24);
  if (!r.count || !r.capacity || r.capacity!=IPC_SYSTEM_CATALOGUE_CAPACITY || r.count>r.capacity ||
      r.boot_selector>2)
    return (orgos_system_catalogue_result_t){.call=bad()};
  return r;
}
orgos_system_application_result_t orgos_system_get_application(uint32_t index) {
  unsigned char reply[IPC_SYSTEM_APPLICATION_SIZE],request[8]={0};
  put32(request,index);
  orgos_system_application_result_t r={0};
  r.call=checked(orgos_ipc_call(IPC_ENDPOINT_SYSTEM,IPC_SYSTEM_APPLICATION,
      request,sizeof(request),reply,sizeof(reply)),sizeof(reply));
  if (r.call.status) return r;
  if (!discovery_header(reply,sizeof(reply),7,&r.result))
    return (orgos_system_application_result_t){.call=bad()};
  if (r.result) return r;
  orgos_system_application_t *i=&r.info;
  i->index=get64(reply+8); i->selector=get64(reply+16);
  i->boot_selected=get64(reply+24);
  memcpy(i->name,reply+32,16); memcpy(i->image,reply+48,32);
  i->entry=get64(reply+80); i->payload_bytes=get64(reply+88);
  i->text_start=get64(reply+96); i->text_bytes=get64(reply+104);
  i->text_mapped=get64(reply+112); i->constants_start=get64(reply+120);
  i->constants_bytes=get64(reply+128); i->constants_mapped=get64(reply+136);
  i->data_start=get64(reply+144); i->data_bytes=get64(reply+152);
  i->bss_start=get64(reply+160); i->bss_bytes=get64(reply+168);
  i->writable_start=get64(reply+176); i->writable_bytes=get64(reply+184);
  i->stack_start=get64(reply+192); i->stack_bytes=get64(reply+200);
  const char *name=i->selector==1 ? "console" : i->selector==2 ? "diagnostic" : NULL;
  if (!name || i->index!=index || i->boot_selected>1 ||
      (i->boot_selected && i->selector!=1) || !zero(reply+208,32))
    return (orgos_system_application_result_t){.call=bad()};
  unsigned int n=0;
  while (n<16 && name[n] && i->name[n]==name[n]) n++;
  if (n==16 || name[n] || !zero((unsigned char *)i->name+n,16-n) ||
      !i->text_bytes || i->text_bytes>i->text_mapped ||
      i->text_mapped>UINT64_MAX-i->text_start ||
      i->entry<i->text_start || i->entry-i->text_start>=i->text_bytes ||
      (i->entry&3) || !i->constants_mapped ||
      i->constants_bytes>i->constants_mapped ||
      i->constants_mapped>UINT64_MAX-i->constants_start ||
      ((i->text_mapped|i->constants_mapped|i->text_start|i->constants_start)&4095) ||
      i->text_mapped>UINT64_MAX-i->constants_mapped ||
      i->data_bytes>UINT64_MAX-i->text_mapped-i->constants_mapped ||
      i->payload_bytes!=i->text_mapped+i->constants_mapped+i->data_bytes ||
      !i->writable_bytes || i->writable_bytes>UINT64_MAX-i->writable_start ||
      i->data_start!=i->writable_start || i->data_bytes>i->writable_bytes ||
      i->bss_start<i->data_start+i->data_bytes ||
      i->bss_start-i->writable_start>i->writable_bytes ||
      i->bss_bytes>i->writable_bytes-(i->bss_start-i->writable_start) ||
      !i->stack_bytes || i->stack_bytes>UINT64_MAX-i->stack_start)
    return (orgos_system_application_result_t){.call=bad()};
  return r;
}
