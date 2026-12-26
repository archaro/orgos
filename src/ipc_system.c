#include "process_limits.h"
#include "ipc_internal.h"
#include "ipc_application.h"
#include "ipc_abi.h"
#include "syscall_abi.h"
#include "system_abi.h"
#include "system_authority.h"
#include "memory_observation_authority.h"
#include "system_information.h"
#include "system_control.h"
#include "kernel_status.h"
#include "kernel_address.h"
#include "kernel_image_layout.h"
#include "application_image.h"
#include "el0_context_diag.h"
#include "development_config.h"
#include "cache.h"
#include "irq.h"
#include "uart.h"
#include "terminal.h"
#include "pcie.h"
#include "gic.h"
#include "usb.h"
#include "xhci.h"
#include "observation_wire.h"

extern char __image_phys_start[], __image_phys_end[], __stack_bottom[], __stack_top[];
_Static_assert(FDT_MAX_DMA_CELLS == 32 && EL0_CONTEXT_COUNT == 2,
    "System protocol static capacities");
_Static_assert(IPC_SYSTEM_AVAILABLE == OBS_PRESENT,
    "System observation publication convention");

// All named wire replies fit the unchanged staged transport.
_Static_assert(IPC_SYSTEM_FDT_INFO_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_FDT_ADDRESSES_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_FDT_DMA_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_FDT_DMA_CELL_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_FDT_DMA_DECODED_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_CACHE_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_CACHE_REGISTERS_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_IRQ_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_IRQ_RECORD_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_IRQ_REQUEST_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_IRQ_REQUEST_STATUS_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_CONTEXT_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_CONTEXT_MAPPING_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_CONTEXT_FAULT_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_CONTEXT_TIMEOUT_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_CONTEXT_DIAGNOSTIC_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_TERMINAL_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_TERMINAL_OWNER_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_MAPPING_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_MAPPING_REGISTERS_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_APPLICATION_LAYOUT_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_APPLICATION_REGION_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_AUDIT_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_AUDIT_CONTROL_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_PCI_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_PCI_REGISTERS_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_PCI_DMA_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_PCI_INTERRUPTS_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_PCI_INTERRUPT_REGISTERS_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_MSI_HOST_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_MSI_IRQ_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_MSI_IRQ_REGISTERS_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_MSI_MODE_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_MSI_TIMING_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_MSI_MODE_REGISTERS_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_EVENT_DISPATCH_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_EVENT_LATENCY_SIZE <= IPC_MAX_REPLY, "System reply bound");
_Static_assert(IPC_SYSTEM_MSI_REARM_SIZE <= IPC_MAX_REPLY, "System reply bound");

// Probe only these two fixed foreground observations, never a caller address.
static bool foreground_translation(uint64_t address, bool write, paddr_t *pa) {
  paddr_t expected;
  mmu_translation_t translation;
  if (!kernel_physical_address(address, 1, &expected) ||
      !(write ? mmu_translate_write(address, &translation) :
        mmu_translate(address, &translation)) || translation.fault ||
      translation.physical_address != expected) return false;
  *pa = translation.physical_address;
  return true;
}
static bool shape(uint64_t operation, size_t *length, size_t *size,
    unsigned int *access) {
  switch (operation) {
    case IPC_SYSTEM_FDT_INFO: *length = 0;
      *size = IPC_SYSTEM_FDT_INFO_SIZE; *access = 0; return true;
    case IPC_SYSTEM_FDT_ADDRESSES: *length = 0;
      *size = IPC_SYSTEM_FDT_ADDRESSES_SIZE; *access = 1; return true;
    case IPC_SYSTEM_FDT_DMA: *length = 0;
      *size = IPC_SYSTEM_FDT_DMA_SIZE; *access = 0; return true;
    case IPC_SYSTEM_FDT_DMA_CELL: *length = 8;
      *size = IPC_SYSTEM_FDT_DMA_CELL_SIZE; *access = 1; return true;
    case IPC_SYSTEM_FDT_DMA_DECODED: *length = 0;
      *size = IPC_SYSTEM_FDT_DMA_DECODED_SIZE; *access = 1; return true;
    case IPC_SYSTEM_CACHE: *length = 0;
      *size = IPC_SYSTEM_CACHE_SIZE; *access = 0; return true;
    case IPC_SYSTEM_CACHE_REGISTERS: *length = 0;
      *size = IPC_SYSTEM_CACHE_REGISTERS_SIZE; *access = 1; return true;
    case IPC_SYSTEM_IRQ: *length = 0;
      *size = IPC_SYSTEM_IRQ_SIZE; *access = 0; return true;
    case IPC_SYSTEM_IRQ_RECORD: *length = 8;
      *size = IPC_SYSTEM_IRQ_RECORD_SIZE; *access = 1; return true;
    case IPC_SYSTEM_IRQ_REQUEST: *length = 8;
      *size = IPC_SYSTEM_IRQ_REQUEST_SIZE; *access = 2; return true;
    case IPC_SYSTEM_IRQ_REQUEST_STATUS: *length = 0;
      *size = IPC_SYSTEM_IRQ_REQUEST_STATUS_SIZE; *access = 2; return true;
    case IPC_SYSTEM_CONTEXT: *length = 16;
      *size = IPC_SYSTEM_CONTEXT_SIZE; *access = 0; return true;
    case IPC_SYSTEM_CONTEXT_MAPPING: *length = 16;
      *size = IPC_SYSTEM_CONTEXT_MAPPING_SIZE; *access = 1; return true;
    case IPC_SYSTEM_CONTEXT_FAULT: *length = 16;
      *size = IPC_SYSTEM_CONTEXT_FAULT_SIZE; *access = 1; return true;
    case IPC_SYSTEM_CONTEXT_TIMEOUT: *length = 16;
      *size = IPC_SYSTEM_CONTEXT_TIMEOUT_SIZE; *access = 1; return true;
    case IPC_SYSTEM_CONTEXT_DIAGNOSTIC: *length = 16;
      *size = IPC_SYSTEM_CONTEXT_DIAGNOSTIC_SIZE; *access = 1; return true;
    case IPC_SYSTEM_TERMINAL: *length = 0;
      *size = IPC_SYSTEM_TERMINAL_SIZE; *access = 0; return true;
    case IPC_SYSTEM_TERMINAL_OWNER: *length = 0;
      *size = IPC_SYSTEM_TERMINAL_OWNER_SIZE; *access = 1; return true;
    case IPC_SYSTEM_MAPPING: *length = 0;
      *size = IPC_SYSTEM_MAPPING_SIZE; *access = 0; return true;
    case IPC_SYSTEM_MAPPING_REGISTERS: *length = 0;
      *size = IPC_SYSTEM_MAPPING_REGISTERS_SIZE; *access = 1; return true;
    case IPC_SYSTEM_APPLICATION_LAYOUT: *length = 0;
      *size = IPC_SYSTEM_APPLICATION_LAYOUT_SIZE; *access = 0; return true;
    case IPC_SYSTEM_APPLICATION_REGION: *length = 8;
      *size = IPC_SYSTEM_APPLICATION_REGION_SIZE; *access = 1; return true;
    case IPC_SYSTEM_AUDIT: *length = 0;
      *size = IPC_SYSTEM_AUDIT_SIZE; *access = 0; return true;
    case IPC_SYSTEM_AUDIT_CONTROL: *length = 8;
      *size = IPC_SYSTEM_AUDIT_CONTROL_SIZE; *access = 3; return true;
    case IPC_SYSTEM_PCI: *length = 0;
      *size = IPC_SYSTEM_PCI_SIZE; *access = 0; return true;
    case IPC_SYSTEM_PCI_REGISTERS: *length = 0;
      *size = IPC_SYSTEM_PCI_REGISTERS_SIZE; *access = 1; return true;
    case IPC_SYSTEM_PCI_DMA: *length = 0;
      *size = IPC_SYSTEM_PCI_DMA_SIZE; *access = 1; return true;
    case IPC_SYSTEM_PCI_INTERRUPTS: *length = 0;
      *size = IPC_SYSTEM_PCI_INTERRUPTS_SIZE; *access = 0; return true;
    case IPC_SYSTEM_PCI_INTERRUPT_REGISTERS: *length = 0;
      *size = IPC_SYSTEM_PCI_INTERRUPT_REGISTERS_SIZE; *access = 1; return true;
    case IPC_SYSTEM_MSI_HOST: *length = 0;
      *size = IPC_SYSTEM_MSI_HOST_SIZE; *access = 1; return true;
    case IPC_SYSTEM_MSI_IRQ: *length = 0;
      *size = IPC_SYSTEM_MSI_IRQ_SIZE; *access = 0; return true;
    case IPC_SYSTEM_MSI_IRQ_REGISTERS: *length = 0;
      *size = IPC_SYSTEM_MSI_IRQ_REGISTERS_SIZE; *access = 1; return true;
    case IPC_SYSTEM_MSI_MODE: *length = 0;
      *size = IPC_SYSTEM_MSI_MODE_SIZE; *access = 0; return true;
    case IPC_SYSTEM_MSI_TIMING: *length = 0;
      *size = IPC_SYSTEM_MSI_TIMING_SIZE; *access = 0; return true;
    case IPC_SYSTEM_MSI_MODE_REGISTERS: *length = 0;
      *size = IPC_SYSTEM_MSI_MODE_REGISTERS_SIZE; *access = 1; return true;
    case IPC_SYSTEM_EVENT_DISPATCH: *length = 0;
      *size = IPC_SYSTEM_EVENT_DISPATCH_SIZE; *access = 0; return true;
    case IPC_SYSTEM_EVENT_LATENCY: *length = 0;
      *size = IPC_SYSTEM_EVENT_LATENCY_SIZE; *access = 0; return true;
    case IPC_SYSTEM_MSI_REARM: *length = 0;
      *size = IPC_SYSTEM_MSI_REARM_SIZE; *access = 0; return true;
  }
  return false;
}

// Private enums are translated explicitly; no native structure/frame escapes.
static uint64_t state(el0_context_state_t n) {
  switch (n) {
    case EL0_CONTEXT_EMPTY: return 0;
    case EL0_CONTEXT_READY: return 1;
    case EL0_CONTEXT_RUNNING: return 2;
    case EL0_CONTEXT_YIELDED: return 3;
    case EL0_CONTEXT_EXITED: return 4;
    case EL0_CONTEXT_FAULTED: return 5;
    case EL0_CONTEXT_SYSCALL: return 6;
    case EL0_CONTEXT_INTERRUPTED: return 7;
    case EL0_CONTEXT_QUARANTINED: return 8;
  }
  return UINT64_MAX;
}
static uint64_t workload(el0_workload_t n) {
  switch (n) {
    case EL0_WORKLOAD_NONE: return 0;
    case EL0_WORKLOAD_DIAGNOSTIC: return 1;
    case EL0_WORKLOAD_APPLICATION: return 2;
  }
  return UINT64_MAX;
}
static uint64_t lifetime(el0_instance_state_t n) {
  switch (n) {
    case EL0_INSTANCE_NONE: return 0;
    case EL0_INSTANCE_LIVE: return 1;
    case EL0_INSTANCE_TERMINATED: return 2;
  }
  return UINT64_MAX;
}
static uint64_t reclaim(instance_reclaim_state_t n) {
  switch (n) {
    case INSTANCE_RECLAIM_NONE: return 0;
    case INSTANCE_RECLAIM_PENDING: return 1;
    case INSTANCE_RECLAIM_BLOCKED: return 2;
    case INSTANCE_RECLAIM_COMPLETE: return 3;
  }
  return UINT64_MAX;
}
static uint64_t termination(el0_termination_t n) {
  switch (n) {
    case EL0_TERMINATION_NONE: return 0;
    case EL0_TERMINATION_EXIT: return 1;
    case EL0_TERMINATION_FAULT: return 2;
    case EL0_TERMINATION_TRUSTED: return 3;
    case EL0_TERMINATION_EXECUTION_TIMEOUT: return 4;
  }
  return UINT64_MAX;
}
static uint64_t completion(el0_completion_reason_t n) {
  switch (n) {
    case EL0_COMPLETION_NONE: return 0;
    case EL0_COMPLETION_DIAGNOSTIC: return 1;
    case EL0_COMPLETION_APPLICATION_EXIT: return 2;
  }
  return UINT64_MAX;
}
static uint64_t terminal_state(terminal_state_t n) {
  switch (n) {
    case TERMINAL_KERNEL: return 0;
    case TERMINAL_GRANT_PENDING: return 1;
    case TERMINAL_APPLICATION: return 2;
    case TERMINAL_RECLAIM_PENDING: return 3;
  }
  return UINT64_MAX;
}

// One bounded observation per operation. Values are encoded individually.
static uint32_t observe(unsigned int sender, uint64_t operation,
    uint32_t index, const el0_context_info_t *context, uint64_t *v) {
  switch (operation) {
    case IPC_SYSTEM_FDT_INFO: {
      const fdt_info_t *i = system_information_fdt();
      if (!i) return IPC_SYSTEM_UNAVAILABLE;
      v[0] = i->total_size; // total_size
      v[1] = i->version; // version
      v[2] = i->last_compatible_version; // compatible_version
      v[3] = i->structure_offset; // structure_offset
      v[4] = i->strings_offset; // strings_offset
      v[5] = i->reservations_offset; // reservations_offset
      v[6] = i->structure_size; // structure_size
      v[7] = i->strings_size; // strings_size
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_FDT_ADDRESSES: {
      const fdt_info_t *i = system_information_fdt();
      vaddr_t va;
      if (!i || !kernel_ram_address(i->address, i->total_size, &va))
        return IPC_SYSTEM_UNAVAILABLE;
      v[0] = fdt_original_address(); // original_pa
      v[1] = i->address; // copy_pa
      v[2] = va; // copy_va
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_FDT_DMA: {
      const fdt_pcie_dma_t *i = system_information_dma();
      if (!i) return IPC_SYSTEM_UNAVAILABLE;
      uint64_t bus, cpu, bytes = 0; uint32_t space;
      bool decoded = system_information_dma_decoded(&bus, &cpu, &bytes, &space);
      v[0] = i->child_address_cells; // child_cells
      v[1] = i->parent_address_cells; // parent_cells
      v[2] = i->size_cells; // size_cells
      v[3] = i->dma_cell_count; // dma_count
      v[4] = i->scb_cell_count; // scb_count
      v[5] = decoded; // decoded
      v[6] = decoded ? bytes : 0; // decoded_bytes
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_FDT_DMA_CELL: {
      const fdt_pcie_dma_t *i = system_information_dma();
      if (!i) return IPC_SYSTEM_UNAVAILABLE;
      unsigned int count = i->dma_cell_count + i->scb_cell_count;
      if (index == count) return IPC_SYSTEM_END;
      // Count-relative invalid indices are rejected before observation.
      v[0] = index; // index
      v[1] = index >= i->dma_cell_count; // kind
      v[2] = index < i->dma_cell_count ? i->dma_cells[index] :
          i->scb_cells[index - i->dma_cell_count]; // value
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_FDT_DMA_DECODED: {
      uint64_t bus, cpu, bytes; uint32_t space;
      if (!system_information_dma_decoded(&bus, &cpu, &bytes, &space))
        return IPC_SYSTEM_UNAVAILABLE;
      v[0] = space; // space_code
      v[1] = bus; // bus_base
      v[2] = cpu; // cpu_base
      v[3] = bytes; // bytes
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_CACHE: {
      cache_info_t i; mmu_info_t m;
      if (!cache_get_info(&i)) return IPC_SYSTEM_UNAVAILABLE;
      mmu_get_info(&m);
      v[0] = i.data_line_size; // data_line
      v[1] = i.instruction_line_size; // instruction_line
      v[2] = !!(m.sctlr & (1ULL << 2)); // data_enabled
      v[3] = !!(m.sctlr & (1ULL << 12)); // instruction_enabled
      v[4] = (i.ctr_el0 >> 28) & 1U; // idc
      v[5] = (i.ctr_el0 >> 29) & 1U; // dic
      v[6] = (i.ctr_el0 >> 14) & 3U; // l1_instruction_policy
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_CACHE_REGISTERS: {
      cache_info_t i; mmu_info_t m;
      if (!cache_get_info(&i)) return IPC_SYSTEM_UNAVAILABLE;
      mmu_get_info(&m);
      v[0] = i.ctr_el0; // ctr
      v[1] = m.sctlr; // sctlr
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_IRQ: {
      execution_watchdog_info_t w; execution_watchdog_read(&w);
      v[0] = irq_count(); // handled
      v[1] = uart_rx_overruns(); // uart_overruns
      v[2] = uart_rx_discards(); // uart_discards
      v[3] = w.ready; // watchdog_ready
      v[4] = w.frequency; // frequency
      v[5] = w.budget_ticks; // budget_ticks
      v[6] = w.arms; // arms
      v[7] = w.returns; // returns
      v[8] = w.timeouts; // timeouts
      v[9] = w.stale_irqs; // stale_irqs
      v[10] = w.max_return_ticks; // max_return_ticks
      v[11] = w.max_arm_ticks; // max_arm_ticks
      v[12] = w.max_disarm_ticks; // max_disarm_ticks
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_IRQ_RECORD: {
      if (index == 2) return IPC_SYSTEM_END;
      // Static trusted copies avoid large exception records on the kernel stack.
      static kernel_irq_record_t records[2];
      if (!kernel_irq_read(records)) return IPC_SYSTEM_UNAVAILABLE;
      if (!records[index].observed) return IPC_SYSTEM_ABSENT;
      const kernel_irq_record_t *r = &records[index];
      v[0] = index; // path
      v[1] = r->observed; // observed
      v[2] = r->complete; // complete
      v[3] = r->verified; // verified
      v[4] = r->source; // source
      v[5] = r->redirected; // redirected
      v[6] = r->entry; // entry
      v[7] = r->handler; // handler
      v[8] = r->handler_pa; // handler_pa
      v[9] = r->sp; // handler_sp
      v[10] = r->stack_pa; // stack_pa
      v[11] = r->frame.elr; // interrupted_pc
      v[12] = r->interrupted_pa; // interrupted_pa
      v[13] = r->frame.sp; // interrupted_sp
      v[14] = r->frame.spsr; // interrupted_pstate
      v[15] = r->count_before; // count_before
      v[16] = r->count_after; // count_after
      v[17] = r->vbar; // vbar
      v[18] = r->mmu.ttbr0; // ttbr0
      v[19] = r->mmu.ttbr1; // ttbr1
      v[20] = r->continuation.elr; // continuation_pc
      v[21] = r->continuation.sp; // continuation_sp
      v[22] = r->continuation.spsr; // continuation_pstate
      v[23] = r->returned_mmu.ttbr0; // returned_ttbr0
      v[24] = r->execution.owner;
      v[25] = r->execution.process.slot;
      v[26] = r->execution.process.instance;
      v[27] = r->execution.entry;
      v[28] = r->sequence;
      v[29] = r->handler_mapping_valid | r->stack_mapping_valid<<1 |
          r->interrupted_mapping_valid<<2;
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_IRQ_REQUEST: {
      system_irq_outcome_t r = system_irq_request(sender, index);
      v[0] = r.outcome; // outcome
      v[1] = r.action; // action
      v[2] = r.serial; // serial
      v[3] = r.reason; // reason
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_IRQ_REQUEST_STATUS: {
      system_irq_outcome_t r = system_irq_request_status(sender);
      v[0] = r.outcome; // outcome
      v[1] = r.action; // action
      v[2] = r.serial; // serial
      v[3] = r.reason; // reason
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_CONTEXT: {
      const el0_context_info_t *i = context;
      v[0] = index; // id
      v[1] = i->instance; // instance
      v[2] = state(i->state); // state
      v[3] = workload(i->workload); // workload
      v[4] = lifetime(i->lifetime); // lifetime
      v[5] = reclaim(i->reclamation); // reclamation
      v[6] = termination(i->termination); // termination
      v[7] = completion(i->completion_reason); // completion
      v[8] = i->completion_reason == EL0_COMPLETION_APPLICATION_EXIT ? (uint32_t)i->exit_status : 0; // exit_status
      v[9] = i->resumptions; // resumptions
      v[10] = i->yields; // yields
      v[11] = i->workload == EL0_WORKLOAD_APPLICATION && el0_context_instance_live(index, i->instance); // live_application
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_CONTEXT_MAPPING: {
      const el0_context_info_t *i = context;
      v[0] = index; // id
      v[1] = i->instance; // instance
      v[2] = i->virtual_stack; // virtual_stack
      v[3] = i->physical_stack; // physical_stack
      v[4] = i->physical_data; // physical_data
      v[5] = i->address_space_root; // root
      v[6] = i->stack_mapping.checked; // stack_checked
      v[7] = i->stack_mapping.valid; // stack_valid
      v[8] = i->stack_mapping.read_physical; // read_pa
      v[9] = i->stack_mapping.write_physical; // write_pa
      v[10] = i->address_space_ok; // space_ok
      v[11] = i->entered_root; // entered_root
      v[12] = i->trapped_root; // trapped_root
      v[13] = i->restored_root; // restored_root
      v[14] = i->kernel_failures; // kernel_failures
      v[15] = i->result; // result
      v[16] = i->expected_daif; // expected_daif
      v[17] = i->resumptions != 0; // switch_checked
      v[18] = i->space_allocated;
      v[19] = i->space_corrupt;
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_CONTEXT_FAULT: {
      el0_context_fault_t f;
      if (!el0_context_get_fault((process_ref_t){index, context->instance},
          &f)) return IPC_SYSTEM_ABSENT;
      v[0] = f.evidence.process.slot; // id
      v[1] = f.evidence.process.instance; // instance
      v[2] = f.far_valid; // far_valid
      v[3] = f.frame.elr; // pc
      v[4] = f.frame.sp; // sp
      v[5] = f.frame.esr; // esr
      v[6] = f.frame.spsr; // pstate
      v[7] = f.far_valid ? f.frame.far : 0; // far
      v[8] = (f.frame.esr >> 26) & 63U; // ec
      v[9] = f.evidence.entry;
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_CONTEXT_TIMEOUT: {
      el0_context_timeout_t t;
      if (!el0_context_get_timeout((process_ref_t){index, context->instance},
          &t)) return IPC_SYSTEM_ABSENT;
      v[0] = t.evidence.process.slot; // id
      v[1] = t.evidence.process.instance; // instance
      v[2] = t.interrupted.elr; // pc
      v[3] = t.interrupted.sp_el0; // sp
      v[4] = t.interrupted.spsr; // pstate
      v[5] = t.execution.entry; // entry
      v[6] = t.execution.started; // started
      v[7] = t.execution.deadline; // deadline
      v[8] = t.execution.irq_at; // irq_at
      v[9] = t.continued_at; // continued_at
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_CONTEXT_DIAGNOSTIC: {
#if ORGOS_DEVELOPMENT
      el0_context_diag_info_t d;
      if (!el0_context_diag_get_info(index, &d)) return IPC_SYSTEM_UNAVAILABLE;
      v[0] = index; // id
      v[1] = context->instance; // instance
      v[2] = d.applicable; // applicable
      v[3] = d.context_failures; // context_failures
      v[4] = d.stack_ok; // stack_ok
      v[5] = d.passed; // passed
      v[6] = d.fault_test; // fault_test
      v[7] = d.fault_test_passed; // fault_passed
      v[8] = d.cross_stack_test; // cross_test
      v[9] = d.own_alias_test; // alias_test
      return IPC_SYSTEM_AVAILABLE;
#else
      if (context->workload != EL0_WORKLOAD_APPLICATION)
        return IPC_SYSTEM_UNAVAILABLE;
      v[0] = index;
      v[1] = context->instance;
      for (unsigned int i = 2; i < 10; i++) v[i] = 0;
      return IPC_SYSTEM_AVAILABLE; // Ordinary applications: not applicable.
#endif
    }
    case IPC_SYSTEM_TERMINAL: {
      terminal_info_t t = terminal_get_info();
      v[0] = terminal_state(t.state); // state
      v[1] = t.instance != 0; // associated
      v[2] = t.transitions; // transitions
      v[3] = uart_rx_overruns(); // uart_overruns
      v[4] = uart_rx_discards(); // uart_discards
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_TERMINAL_OWNER: {
      terminal_info_t t = terminal_get_info();
      if (!t.instance) return IPC_SYSTEM_UNAVAILABLE;
      el0_context_info_t i;
      if (!el0_context_get_info(t.context_id, &i) || i.instance != t.instance)
        return IPC_SYSTEM_UNAVAILABLE;
      v[0] = terminal_state(t.state); // state
      v[1] = t.context_id; // context_id
      v[2] = t.instance; // instance
      v[3] = reclaim(i.reclamation); // reclamation
      v[4] = t.transitions; // transitions
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_MAPPING: {
      const mmu_address_space_t *upper = mmu_high_address_space();
      v[0] = mmu_enabled(); // enabled
      v[1] = mmu_physical_address_bits(); // physical_bits
      v[2] = mmu_granule_4k_supported(); // granule_4k
      v[3] = KERNEL_IMAGE_LIMIT; // image_capacity
      v[4] = (uintptr_t)__image_phys_end - (uintptr_t)__image_phys_start; // image_bytes
      v[5] = kernel_image_blocks((uintptr_t)__image_phys_end) * KERNEL_IMAGE_BLOCK_SIZE; // protected_bytes
      v[6] = KERNEL_UPPER_TABLE_CAPACITY; // table_capacity
      v[7] = upper ? upper->table_count : 0; // table_count
      v[8] = (uintptr_t)__stack_top - (uintptr_t)__stack_bottom; // kernel_stack_bytes
      v[9] = EL0_CONTEXT_COUNT; // contexts
      v[10] = MMU_BLOCK_SIZE; // user_window_bytes
      v[11] = mmu_kernel_valid(); // kernel_valid
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_MAPPING_REGISTERS: {
      mmu_info_t i; mmu_get_info(&i);
      v[0] = i.sctlr; // sctlr
      v[1] = i.tcr; // tcr
      v[2] = i.mair; // mair
      v[3] = i.ttbr0; // ttbr0
      v[4] = i.ttbr1; // ttbr1
      v[5] = kernel_read_vbar(); // vbar
      v[6] = (uintptr_t)__image_phys_start; // image_base
      v[7] = (uintptr_t)__image_phys_end; // image_end
      v[8] = (uintptr_t)__stack_bottom; // stack_base
      v[9] = (uintptr_t)__stack_top; // stack_top
      v[10] = kernel_foreground_observation.pc; // foreground_pc
      v[11] = kernel_foreground_observation.sp; // foreground_sp
      paddr_t pc_pa = 0, sp_pa = 0;
      v[12] = foreground_translation(kernel_foreground_observation.pc, false, &pc_pa);
      v[13] = pc_pa;
      v[14] = kernel_foreground_observation.sp >= 16 &&
          foreground_translation(kernel_foreground_observation.sp - 16, true, &sp_pa);
      v[15] = sp_pa;
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_APPLICATION_LAYOUT: {
      const user_space_t *space=el0_context_slot_space(sender);
      const application_image_t *i=space ? space->image : NULL;
      const application_t *application=application_image_owner(i);
      if (!application) return IPC_SYSTEM_UNAVAILABLE;
      v[0] = i->text.capacity_end - i->text.start; // text_capacity
      v[1] = i->text.end - i->text.start; // text_occupied
      v[2] = i->text.mapping_end - i->text.start; // text_mapped
      v[3] = 0; // text_copy
      v[4] = i->constants.capacity_end - i->constants.start; // constants_capacity
      v[5] = i->constants.end - i->constants.start; // constants_occupied
      v[6] = i->constants.mapping_end - i->constants.start; // constants_mapped
      v[7] = i->constants.end - i->constants.start; // constants_copy
      v[8] = i->writable.end - i->writable.start; // writable_capacity
      v[9] = i->data_size; // initialized_bytes
      v[10] = i->bss.end - i->bss.start; // bss_bytes
      v[11] = i->writable.end - i->writable.start; // writable_mapped
      v[12] = i->writable.end - i->writable.start; // writable_copy
      v[13] = i->stack.end - i->stack.start; // stack_capacity
      v[14] = i->stack.end - i->stack.start; // stack_mapped
      v[15] = i->stack.end - i->stack.start; // stack_copy
      v[16] = i->payload_size; // payload_bytes
      v[17] = 0; // stack_occupied_known
      v[18]=application->selector;
      memcpy(&v[19],i->identity.bytes,sizeof(i->identity.bytes));
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_APPLICATION_REGION: {
      if (index == 4) return IPC_SYSTEM_END;
      const user_space_t *space=el0_context_slot_space(sender);
      const application_image_t *i=space ? space->image : NULL;
      const application_t *application=application_image_owner(i);
      if (!application) return IPC_SYSTEM_UNAVAILABLE;
      const application_immutable_t *r = index ? &i->constants : &i->text;
      uint64_t start = index < 2 ? r->start : index == 2 ? i->writable.start : i->stack.start;
      uint64_t end = index < 2 ? r->capacity_end : index == 2 ? i->writable.end : i->stack.end;
      uint64_t occupied = index < 2 ? r->end : index == 2 ? i->bss.end : start;
      uint64_t mapped = index < 2 ? r->mapping_end : end;
      v[0] = index; // index
      v[1] = start; // capacity_start
      v[2] = end; // capacity_end
      v[3] = start; // occupied_start
      v[4] = occupied; // occupied_end
      v[5] = start; // mapped_start
      v[6] = mapped; // mapped_end
      v[7] = index == 0 ? 0 : start; // copy_start
      v[8] = index == 0 ? 0 : index < 2 ? occupied : end; // copy_end
      v[9] = index == 2 ? i->data_size : 0; // initialized_bytes
      v[10] = index == 2 ? i->bss.start : 0; // bss_start
      v[11] = index == 2 ? i->bss.end : 0; // bss_end
      v[12] = index != 3; // occupied_known
      v[13]=application->selector;
      memcpy(&v[14],i->identity.bytes,sizeof(i->identity.bytes));
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_AUDIT: {
      mmu_audit_info_t i; mmu_audit_read(&i);
      v[0] = i.active; // active
      v[1] = i.calls; // calls
      v[2] = i.failures; // failures
      v[3] = i.total_us; // total_us
      v[4] = i.max_us; // max_us
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_AUDIT_CONTROL: {
      if (index == IPC_SYSTEM_START) mmu_audit_start();
      else mmu_audit_stop();
      mmu_audit_info_t i; mmu_audit_read(&i);
      v[0] = i.active; // active
      v[1] = i.calls; // calls
      v[2] = i.failures; // failures
      v[3] = i.total_us; // total_us
      v[4] = i.max_us; // max_us
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_PCI: {
      pcie_info_t i; pcie_probe(&i);
      v[0] = i.root_complex; // root_complex
      v[1] = i.link_up; // link_up
      v[2] = i.root_vendor; // root_vendor
      v[3] = i.root_device; // root_device
      v[4] = i.secondary_bus; // secondary_bus
      v[5] = i.subordinate_bus; // subordinate_bus
      v[6] = i.endpoint_present; // endpoint_present
      v[7] = i.endpoint_vendor; // endpoint_vendor
      v[8] = i.endpoint_device; // endpoint_device
      v[9] = i.endpoint_class; // endpoint_class
      v[10] = pcie_xhci_ready(); // xhci_ready
      v[11] = usb_service_available(); // usb_available
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_PCI_REGISTERS: {
      pcie_info_t i; pcie_probe(&i);
      v[0] = i.status; // status
      v[1] = i.revision; // revision
      v[2] = i.endpoint_bar0; // bar0
      v[3] = i.endpoint_bar1; // bar1
      v[4] = i.endpoint_present; // bars_valid
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_PCI_DMA: {
      pcie_dma_info_t i;
      if (!pcie_dma_probe(&i)) return IPC_SYSTEM_UNAVAILABLE;
      pcie_dma_window_t w; pcie_dma_window_read(&w);
      v[0] = i.misc_ctrl; // misc_control
      v[1] = i.bar2_lo; // bar2_low
      v[2] = i.bar2_hi; // bar2_high
      v[3] = i.bar3_lo; // bar3_low
      v[4] = i.endian_ctrl; // endian_control
      v[5] = i.bar1_lo; // bar1_low
      v[6] = i.bar1_hi; // bar1_high
      v[7] = w.configured; // configured
      v[8] = w.bus_base; // bus_base
      v[9] = w.cpu_base; // cpu_base
      v[10] = w.aperture_bytes; // aperture_bytes
      v[11] = w.software_limit_bytes; // software_limit_bytes
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_PCI_INTERRUPTS: {
      pcie_xhci_interrupt_info_t i;
      if (!pcie_xhci_get_interrupt_info(&i)) return IPC_SYSTEM_UNAVAILABLE;
      v[0] = i.interrupt_line; // interrupt_line
      v[1] = i.interrupt_pin; // interrupt_pin
      v[2] = i.capabilities_present; // capabilities
      v[3] = i.msi_present; // msi_present
      v[4] = i.msi_enabled; // msi_enabled
      v[5] = i.msi_64bit; // msi_64bit
      v[6] = i.msix_present; // msix_present
      v[7] = i.msix_enabled; // msix_enabled
      v[8] = i.msix_masked; // msix_masked
      v[9] = i.capabilities_scanned; // capabilities_scanned
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_PCI_INTERRUPT_REGISTERS: {
      pcie_xhci_interrupt_info_t i;
      if (!pcie_xhci_get_interrupt_info(&i)) return IPC_SYSTEM_UNAVAILABLE;
      v[0] = i.msi_offset; // msi_offset
      v[1] = i.msix_offset; // msix_offset
      v[2] = i.msi_control; // msi_control
      v[3] = i.msix_control; // msix_control
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_MSI_HOST: {
      pcie_msi_host_info_t i;
      if (!pcie_msi_host_probe(&i)) return IPC_SYSTEM_UNAVAILABLE;
      v[0] = i.revision; // revision
      v[1] = i.target_lo; // target_low
      v[2] = i.target_hi; // target_high
      v[3] = i.data_config; // data_config
      v[4] = i.interrupt_status; // pending
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_MSI_IRQ: {
      usb_msi_notification_info_t i = {0};
      bool valid = usb_msi_notification_get_info(&i);
      v[0] = irq_pcie_msi_count(); // total
      v[1] = irq_pcie_msi_hardware_count(); // hardware
      bool last_valid = irq_pcie_msi_last_valid();
      v[2] = last_valid ? irq_pcie_msi_last_time_us() : 0; // last_time_us
      v[3] = valid; // notification_valid
      v[4] = valid ? i.irq_sequence : 0; // irq_sequence
      v[5] = valid ? i.last_observed : 0; // last_observed
      v[6] = valid ? i.notifications : 0; // notifications
      v[7] = valid ? i.service_passes : 0; // service_passes
      v[8] = last_valid; // last_time_valid
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_MSI_IRQ_REGISTERS: {
      gic_pcie_msi_info_t g = {0}; pcie_msi_host_info_t h = {0};
      bool gv = gic_get_pcie_msi_info(&g), hv = pcie_msi_host_probe(&h);
      bool last_valid = irq_pcie_msi_last_valid();
      v[0] = last_valid ? irq_pcie_msi_last_status() : 0; // last_status
      v[1] = gv; // gic_valid
      v[2] = gv ? g.enabled : 0; // enabled
      v[3] = gv ? g.pending : 0; // pending
      v[4] = gv ? g.edge_triggered : 0; // edge_triggered
      v[5] = gv ? g.priority : 0; // priority
      v[6] = gv ? g.targets : 0; // targets
      v[7] = hv; // host_valid
      v[8] = hv ? h.interrupt_status : 0; // host_pending
      v[9] = last_valid; // last_status_valid
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_MSI_MODE: {
      usb_msi_mode_info_t i;
      if (!usb_msi_mode_get_info(&i)) return IPC_SYSTEM_UNAVAILABLE;
      v[0] = i.enabled; // enabled
      v[1] = i.faulted; // faulted
      v[2] = i.disarm_failed; // disarm_failed
      v[3] = usb_service_available(); // usb_available
      v[4] = i.last_rearmed; // last_rearmed
      v[5] = i.rearms; // rearms
      v[6] = i.failures; // failures
      v[7] = i.fault_stage; // fault_stage
      v[8] = i.pending_deferrals; // pending_deferrals
      v[9] = i.unexpected_pending; // unexpected_pending
      v[10] = i.irq_dispatches; // irq_dispatches
      v[11] = i.catchup_dispatches; // catchup_dispatches
      v[12] = i.fallback_dispatches; // fallback_dispatches
      v[13] = i.skipped_dispatches; // skipped_dispatches
      v[14] = i.fallback_progress; // fallback_progress
      v[15] = i.fallback_idle; // fallback_idle
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_MSI_TIMING: {
      usb_msi_mode_info_t i;
      if (!usb_msi_mode_get_info(&i)) return IPC_SYSTEM_UNAVAILABLE;
      v[0] = i.response_samples; // samples
      v[1] = i.response_total_us; // total_us
      v[2] = i.response_max_us; // max_us
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_MSI_MODE_REGISTERS: {
      usb_msi_mode_info_t i;
      if (!usb_msi_mode_get_info(&i)) return IPC_SYSTEM_UNAVAILABLE;
      v[0] = i.fault_host_valid ? i.fault_host_pending : 0; // fault_pending
      v[1] = i.last_rearm_valid ? i.last_rearm_iman : 0; // last_rearm_iman
      v[2] = i.last_rearm_valid ? i.last_rearm_erdp : 0; // last_rearm_erdp
      v[3] = i.fault_host_valid;
      v[4] = i.last_rearm_valid;
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_EVENT_DISPATCH: {
      usb_event_dispatch_stats_t i;
      if (!usb_event_dispatch_get_stats(&i)) return IPC_SYSTEM_UNAVAILABLE;
      v[0] = i.calls; // calls
      v[1] = i.idle; // idle
      v[2] = i.progress; // progress
      v[3] = i.errors; // errors
      v[4] = i.zero_us; // zero_us
      v[5] = i.total_us; // total_us
      v[6] = i.max_us; // max_us
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_EVENT_LATENCY: {
      xhci_event_latency_stats_t i;
      if (!xhci_event_latency_get_stats(&i)) return IPC_SYSTEM_UNAVAILABLE;
      v[0] = i.foreground_events; // foreground_events
      v[1] = i.synchronous_events; // synchronous_events
      v[2] = i.port_wait_events; // port_wait_events
      v[3] = i.correlated_events; // correlated_events
      v[4] = i.uncorrelated_events; // uncorrelated_events
      v[5] = i.foreground_samples; // foreground_samples
      v[6] = i.synchronous_samples; // synchronous_samples
      v[7] = i.port_wait_samples; // port_wait_samples
      v[8] = i.latency_total_us; // latency_total_us
      v[9] = i.latency_max_us; // latency_max_us
      v[10] = i.foreground_latency_us; // foreground_latency_us
      v[11] = i.synchronous_latency_us; // synchronous_latency_us
      v[12] = i.port_wait_latency_us; // port_wait_latency_us
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_MSI_REARM: {
      usb_msi_mode_info_t i;
      if (!usb_msi_mode_get_info(&i)) return IPC_SYSTEM_UNAVAILABLE;
      v[0] = i.rearm_iman_pending; // iman_pending
      v[1] = i.rearm_ehb_busy; // ehb_busy
      v[2] = i.rearm_both_clear; // both_clear
      v[3] = i.rearm_state_failures; // state_failures
      v[4] = i.post_rearm_checks; // post_checks
      v[5] = i.post_rearm_idle; // post_idle
      v[6] = i.post_rearm_progress; // post_progress
      v[7] = i.post_rearm_failures; // post_failures
      v[8] = i.post_rearm_irq_changes; // post_irq_changes
      return IPC_SYSTEM_AVAILABLE;
    }
  }
  return IPC_SYSTEM_UNAVAILABLE;
}

ipc_result_t ipc_system(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity) {
  if (operation == IPC_SYSTEM_EVIDENCE)
    return ipc_execution_evidence(sender, request, length, reply, capacity);
  if (operation >= IPC_SYSTEM_SUPERVISOR &&
      operation <= IPC_SYSTEM_SUPERVISOR_TIMEOUT)
    return ipc_console_supervisor(sender, operation, request, length, reply, capacity);
  if (operation == IPC_SYSTEM_SET_MSI_MODE)
    return ipc_system_msi_policy(sender, request, length, reply, capacity);
  if (!ipc_application_eligible(sender))
    return (ipc_result_t){SYSCALL_EACCES, 0};
  size_t expected, size; unsigned int access;
  if (!shape(operation, &expected, &size, &access))
    return (ipc_result_t){SYSCALL_ENOSYS, 0};
  if ((access == 1 && !memory_observation_authority_authorized(sender)) ||
      (access == 2 && !system_irq_authority_authorized(sender)) ||
      (access == 3 && !system_audit_authority_authorized(sender)))
    return (ipc_result_t){SYSCALL_EACCES, 0};
  if (length != expected || (expected && (!request || obs_get32(request + 4))))
    return (ipc_result_t){SYSCALL_EINVAL, 0};
  if (capacity < size) return (ipc_result_t){SYSCALL_ENOBUFS, 0};
  uint32_t index = expected ? obs_get32(request) : 0;
  bool context_op = operation >= IPC_SYSTEM_CONTEXT &&
      operation <= IPC_SYSTEM_CONTEXT_DIAGNOSTIC;
  bool action = operation == IPC_SYSTEM_IRQ_REQUEST ||
      operation == IPC_SYSTEM_AUDIT_CONTROL;
  if ((action && index != 1 && index != 2) ||
      (operation == IPC_SYSTEM_IRQ_RECORD && index > 2) ||
      (operation == IPC_SYSTEM_APPLICATION_REGION && index > 4) ||
      (operation == IPC_SYSTEM_FDT_DMA_CELL && index > FDT_MAX_DMA_CELLS + 8) ||
      (context_op && (index >= EL0_CONTEXT_COUNT ||
       (operation != IPC_SYSTEM_CONTEXT && !obs_get64(request + 8) &&
        !(operation == IPC_SYSTEM_CONTEXT_MAPPING && el0_context_empty(index))))))
    return (ipc_result_t){SYSCALL_EINVAL, 0};
  if (operation == IPC_SYSTEM_FDT_DMA_CELL) {
    const fdt_pcie_dma_t *d = system_information_dma();
    if (d && index > d->dma_cell_count + d->scb_cell_count)
      return (ipc_result_t){SYSCALL_EINVAL, 0};
  }
  el0_context_info_t context = {0};
  uint32_t result = IPC_SYSTEM_AVAILABLE;
  if (context_op) {
    if (!el0_context_get_info(index, &context)) result = IPC_SYSTEM_UNAVAILABLE;
    else if (obs_get64(request + 8) && obs_get64(request + 8) != context.instance)
      result = IPC_SYSTEM_STALE;
  }
  uint64_t values[31] = {0};
  if (result == IPC_SYSTEM_AVAILABLE)
    result = observe(sender, operation, index, &context, values);
  obs_publish(reply, size, result, values);
  return (ipc_result_t){SYSCALL_OK, size};
}
