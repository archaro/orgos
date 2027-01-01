#pragma once
#include <orgos/syscall.h>
#include <stdbool.h>
#include <stdint.h>
#include <system_abi.h>

// All observations are copied values, never access or execution capabilities.
typedef struct { int64_t status; bool bad_reply; } orgos_system_call_t;

typedef struct {
  uint64_t total_size;
  uint64_t version;
  uint64_t compatible_version;
  uint64_t structure_offset;
  uint64_t strings_offset;
  uint64_t reservations_offset;
  uint64_t structure_size;
  uint64_t strings_size;
} orgos_system_fdt_info_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_fdt_info_t info;
} orgos_system_fdt_info_result_t;
orgos_system_fdt_info_result_t orgos_system_get_fdt_info(void);

typedef struct {
  uint64_t original_pa;
  uint64_t copy_pa;
  uint64_t copy_va;
} orgos_system_fdt_addresses_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_fdt_addresses_t info;
} orgos_system_fdt_addresses_result_t;
orgos_system_fdt_addresses_result_t orgos_system_get_fdt_addresses(void);

typedef struct {
  uint64_t child_cells;
  uint64_t parent_cells;
  uint64_t size_cells;
  uint64_t dma_count;
  uint64_t scb_count;
  uint64_t decoded;
  uint64_t decoded_bytes;
} orgos_system_fdt_dma_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_fdt_dma_t info;
} orgos_system_fdt_dma_result_t;
orgos_system_fdt_dma_result_t orgos_system_get_fdt_dma(void);

typedef struct {
  uint64_t index;
  uint64_t kind;
  uint64_t value;
} orgos_system_fdt_dma_cell_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_fdt_dma_cell_t info;
} orgos_system_fdt_dma_cell_result_t;
orgos_system_fdt_dma_cell_result_t orgos_system_get_fdt_dma_cell(uint32_t index);

typedef struct {
  uint64_t space_code;
  uint64_t bus_base;
  uint64_t cpu_base;
  uint64_t bytes;
} orgos_system_fdt_dma_decoded_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_fdt_dma_decoded_t info;
} orgos_system_fdt_dma_decoded_result_t;
orgos_system_fdt_dma_decoded_result_t orgos_system_get_fdt_dma_decoded(void);

typedef struct {
  uint64_t data_line;
  uint64_t instruction_line;
  uint64_t data_enabled;
  uint64_t instruction_enabled;
  uint64_t idc;
  uint64_t dic;
  uint64_t l1_instruction_policy;
} orgos_system_cache_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_cache_t info;
} orgos_system_cache_result_t;
orgos_system_cache_result_t orgos_system_get_cache(void);

typedef struct {
  uint64_t ctr;
  uint64_t sctlr;
} orgos_system_cache_registers_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_cache_registers_t info;
} orgos_system_cache_registers_result_t;
orgos_system_cache_registers_result_t orgos_system_get_cache_registers(void);

typedef struct {
  uint64_t handled;
  uint64_t uart_overruns;
  uint64_t uart_discards;
  uint64_t watchdog_ready;
  uint64_t frequency;
  uint64_t budget_ticks;
  uint64_t arms;
  uint64_t returns;
  uint64_t timeouts;
  uint64_t stale_irqs;
  uint64_t max_return_ticks;
  uint64_t max_arm_ticks;
  uint64_t max_disarm_ticks;
  uint64_t quantum_ticks, preemptions, max_preemption_return_ticks, fatal_diagnostic_ticks;
} orgos_system_irq_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_irq_t info;
} orgos_system_irq_result_t;
orgos_system_irq_result_t orgos_system_get_irq(void);

typedef struct {
  uint64_t path;
  uint64_t observed;
  uint64_t complete;
  uint64_t verified;
  uint64_t source;
  uint64_t redirected;
  uint64_t entry;
  uint64_t handler;
  uint64_t handler_pa;
  uint64_t handler_sp;
  uint64_t stack_pa;
  uint64_t interrupted_pc;
  uint64_t interrupted_pa;
  uint64_t interrupted_sp;
  uint64_t interrupted_pstate;
  uint64_t count_before;
  uint64_t count_after;
  uint64_t vbar;
  uint64_t ttbr0;
  uint64_t ttbr1;
  uint64_t continuation_pc;
  uint64_t continuation_sp;
  uint64_t continuation_pstate;
  uint64_t returned_ttbr0;
  uint64_t owner, process_slot, process_instance, execution_entry, sequence;
  uint64_t mapping_valid; // Handler, stack and interrupted PA bits 0..2.
} orgos_system_irq_record_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_irq_record_t info;
} orgos_system_irq_record_result_t;
orgos_system_irq_record_result_t orgos_system_get_irq_record(uint32_t index);

typedef struct {
  uint64_t outcome;
  uint64_t action;
  uint64_t serial;
  uint64_t reason;
} orgos_system_irq_request_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_irq_request_t info;
} orgos_system_irq_request_result_t;
orgos_system_irq_request_result_t orgos_system_request_irq(uint32_t action);

typedef struct {
  uint64_t outcome;
  uint64_t action;
  uint64_t serial;
  uint64_t reason;
} orgos_system_irq_request_status_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_irq_request_status_t info;
} orgos_system_irq_request_status_result_t;
orgos_system_irq_request_status_result_t orgos_system_get_irq_request_status(void);

typedef struct {
  uint64_t id;
  uint64_t instance;
  uint64_t state; // IPC_SYSTEM_PROCESS_*; STAGED is live, never entered.
  uint64_t workload;
  uint64_t lifetime;
  uint64_t reclamation;
  uint64_t termination;
  uint64_t completion;
  uint64_t exit_status;
  uint64_t resumptions;
  uint64_t yields;
  uint64_t live_application;
  uint64_t application_selector, association_available;
  uint64_t space_allocated, space_corrupt, space_ok, kernel_failures, result;
  unsigned char image[32];
  uint64_t policy, preemptions, execution_ticks, remaining_ticks, timeouts;
  uint64_t wait_kind, wait_deadline; // Deadline uses orgos_get_uptime() microseconds.
} orgos_system_process_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_process_t info;
} orgos_system_process_result_t;
orgos_system_process_result_t orgos_system_get_process(uint32_t id, uint64_t instance);

typedef struct {
  uint64_t id;
  uint64_t instance;
  uint64_t virtual_stack;
  uint64_t physical_stack;
  uint64_t physical_data;
  uint64_t root;
  uint64_t stack_checked;
  uint64_t stack_valid;
  uint64_t read_pa;
  uint64_t write_pa;
  uint64_t space_ok;
  uint64_t entered_root;
  uint64_t trapped_root;
  uint64_t restored_root;
  uint64_t kernel_failures;
  uint64_t result;
  uint64_t expected_daif;
  uint64_t switch_checked;
  uint64_t space_allocated, space_corrupt;
} orgos_system_process_mapping_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_process_mapping_t info;
} orgos_system_process_mapping_result_t;
orgos_system_process_mapping_result_t orgos_system_get_process_mapping(uint32_t id, uint64_t instance);

typedef struct {
  uint64_t id;
  uint64_t instance;
  uint64_t far_valid;
  uint64_t pc;
  uint64_t sp;
  uint64_t esr;
  uint64_t pstate;
  uint64_t far;
  uint64_t ec;
  uint64_t entry;
} orgos_system_process_fault_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_process_fault_t info;
} orgos_system_process_fault_result_t;
orgos_system_process_fault_result_t orgos_system_get_process_fault(uint32_t id, uint64_t instance);

typedef struct {
  uint64_t id;
  uint64_t instance;
  uint64_t pc;
  uint64_t sp;
  uint64_t pstate;
  uint64_t entry;
  uint64_t started;
  uint64_t deadline; // Fatal deadline; can differ from the quantum comparator.
  uint64_t irq_at;
  uint64_t continued_at;
  uint64_t ended_at, vector;
} orgos_system_process_timeout_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_process_timeout_t info;
} orgos_system_process_timeout_result_t;
orgos_system_process_timeout_result_t orgos_system_get_process_timeout(uint32_t id, uint64_t instance);

typedef struct {
  uint64_t id;
  uint64_t instance;
  uint64_t applicable;
  uint64_t context_failures;
  uint64_t stack_ok;
  uint64_t passed;
  uint64_t fault_test;
  uint64_t fault_passed;
  uint64_t cross_test;
  uint64_t alias_test;
} orgos_system_process_diagnostic_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_process_diagnostic_t info;
} orgos_system_process_diagnostic_result_t;
orgos_system_process_diagnostic_result_t orgos_system_get_process_diagnostic(uint32_t id, uint64_t instance);

typedef struct {
  uint64_t state;
  uint64_t associated;
  uint64_t transitions;
  uint64_t uart_overruns;
  uint64_t uart_discards;
} orgos_system_terminal_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_terminal_t info;
} orgos_system_terminal_result_t;
orgos_system_terminal_result_t orgos_system_get_terminal(void);

typedef struct {
  uint64_t state;
  uint64_t context_id;
  uint64_t instance;
  uint64_t reclamation;
  uint64_t transitions;
} orgos_system_terminal_owner_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_terminal_owner_t info;
} orgos_system_terminal_owner_result_t;
orgos_system_terminal_owner_result_t orgos_system_get_terminal_owner(void);

typedef struct {
  uint64_t enabled;
  uint64_t physical_bits;
  uint64_t granule_4k;
  uint64_t image_capacity;
  uint64_t image_bytes;
  uint64_t protected_bytes;
  uint64_t table_capacity;
  uint64_t table_count;
  uint64_t kernel_stack_bytes;
  uint64_t contexts;
  uint64_t user_window_bytes;
  uint64_t kernel_valid;
} orgos_system_mapping_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_mapping_t info;
} orgos_system_mapping_result_t;
orgos_system_mapping_result_t orgos_system_get_mapping(void);

typedef struct {
  uint64_t sctlr;
  uint64_t tcr;
  uint64_t mair;
  uint64_t ttbr0;
  uint64_t ttbr1;
  uint64_t vbar;
  uint64_t image_base;
  uint64_t image_end;
  uint64_t stack_base;
  uint64_t stack_top;
  uint64_t foreground_pc;
  uint64_t foreground_sp;
  uint64_t foreground_pc_valid;
  uint64_t foreground_pc_pa;
  uint64_t foreground_stack_valid;
  uint64_t foreground_stack_pa;
} orgos_system_mapping_registers_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_mapping_registers_t info;
} orgos_system_mapping_registers_result_t;
orgos_system_mapping_registers_result_t orgos_system_get_mapping_registers(void);

typedef struct {
  uint64_t text_capacity;
  uint64_t text_occupied;
  uint64_t text_mapped;
  uint64_t text_copy;
  uint64_t constants_capacity;
  uint64_t constants_occupied;
  uint64_t constants_mapped;
  uint64_t constants_copy;
  uint64_t writable_capacity;
  uint64_t initialized_bytes;
  uint64_t bss_bytes;
  uint64_t writable_mapped;
  uint64_t writable_copy;
  uint64_t stack_capacity;
  uint64_t stack_mapped;
  uint64_t stack_copy;
  uint64_t payload_bytes;
  uint64_t stack_occupied_known;
  uint64_t application_selector;
  unsigned char image_identity[32];
} orgos_system_application_layout_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_application_layout_t info;
} orgos_system_application_layout_result_t;
orgos_system_application_layout_result_t orgos_system_get_application_layout(void);

typedef struct {
  uint64_t index;
  uint64_t capacity_start;
  uint64_t capacity_end;
  uint64_t occupied_start;
  uint64_t occupied_end;
  uint64_t mapped_start;
  uint64_t mapped_end;
  uint64_t copy_start;
  uint64_t copy_end;
  uint64_t initialized_bytes;
  uint64_t bss_start;
  uint64_t bss_end;
  uint64_t occupied_known;
  uint64_t application_selector;
  unsigned char image_identity[32];
} orgos_system_application_region_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_application_region_t info;
} orgos_system_application_region_result_t;
orgos_system_application_region_result_t orgos_system_get_application_region(uint32_t index);

typedef struct {
  uint64_t active;
  uint64_t calls;
  uint64_t failures;
  uint64_t total_us;
  uint64_t max_us;
} orgos_system_audit_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_audit_t info;
} orgos_system_audit_result_t;
orgos_system_audit_result_t orgos_system_get_audit(void);

typedef struct {
  uint64_t active;
  uint64_t calls;
  uint64_t failures;
  uint64_t total_us;
  uint64_t max_us;
} orgos_system_audit_control_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_audit_control_t info;
} orgos_system_audit_control_result_t;
orgos_system_audit_control_result_t orgos_system_set_audit_control(uint32_t action);

typedef struct {
  uint64_t root_complex;
  uint64_t link_up;
  uint64_t root_vendor;
  uint64_t root_device;
  uint64_t secondary_bus;
  uint64_t subordinate_bus;
  uint64_t endpoint_present;
  uint64_t endpoint_vendor;
  uint64_t endpoint_device;
  uint64_t endpoint_class;
  uint64_t xhci_ready;
  uint64_t usb_available;
} orgos_system_pci_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_pci_t info;
} orgos_system_pci_result_t;
orgos_system_pci_result_t orgos_system_get_pci(void);

typedef struct {
  uint64_t status;
  uint64_t revision;
  uint64_t bar0;
  uint64_t bar1;
  uint64_t bars_valid;
} orgos_system_pci_registers_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_pci_registers_t info;
} orgos_system_pci_registers_result_t;
orgos_system_pci_registers_result_t orgos_system_get_pci_registers(void);

typedef struct {
  uint64_t misc_control;
  uint64_t bar2_low;
  uint64_t bar2_high;
  uint64_t bar3_low;
  uint64_t endian_control;
  uint64_t bar1_low;
  uint64_t bar1_high;
  uint64_t configured;
  uint64_t bus_base;
  uint64_t cpu_base;
  uint64_t aperture_bytes;
  uint64_t software_limit_bytes;
} orgos_system_pci_dma_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_pci_dma_t info;
} orgos_system_pci_dma_result_t;
orgos_system_pci_dma_result_t orgos_system_get_pci_dma(void);

typedef struct {
  uint64_t interrupt_line;
  uint64_t interrupt_pin;
  uint64_t capabilities;
  uint64_t msi_present;
  uint64_t msi_enabled;
  uint64_t msi_64bit;
  uint64_t msix_present;
  uint64_t msix_enabled;
  uint64_t msix_masked;
  uint64_t capabilities_scanned;
} orgos_system_pci_interrupts_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_pci_interrupts_t info;
} orgos_system_pci_interrupts_result_t;
orgos_system_pci_interrupts_result_t orgos_system_get_pci_interrupts(void);

typedef struct {
  uint64_t msi_offset;
  uint64_t msix_offset;
  uint64_t msi_control;
  uint64_t msix_control;
} orgos_system_pci_interrupt_registers_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_pci_interrupt_registers_t info;
} orgos_system_pci_interrupt_registers_result_t;
orgos_system_pci_interrupt_registers_result_t orgos_system_get_pci_interrupt_registers(void);

typedef struct {
  uint64_t revision;
  uint64_t target_low;
  uint64_t target_high;
  uint64_t data_config;
  uint64_t pending;
} orgos_system_msi_host_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_msi_host_t info;
} orgos_system_msi_host_result_t;
orgos_system_msi_host_result_t orgos_system_get_msi_host(void);

typedef struct {
  uint64_t total;
  uint64_t hardware;
  uint64_t last_time_us;
  uint64_t notification_valid;
  uint64_t irq_sequence;
  uint64_t last_observed;
  uint64_t notifications;
  uint64_t service_passes;
  uint64_t last_time_valid;
} orgos_system_msi_irq_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_msi_irq_t info;
} orgos_system_msi_irq_result_t;
orgos_system_msi_irq_result_t orgos_system_get_msi_irq(void);

typedef struct {
  uint64_t last_status;
  uint64_t gic_valid;
  uint64_t enabled;
  uint64_t pending;
  uint64_t edge_triggered;
  uint64_t priority;
  uint64_t targets;
  uint64_t host_valid;
  uint64_t host_pending;
  uint64_t last_status_valid;
} orgos_system_msi_irq_registers_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_msi_irq_registers_t info;
} orgos_system_msi_irq_registers_result_t;
orgos_system_msi_irq_registers_result_t orgos_system_get_msi_irq_registers(void);

typedef struct {
  uint64_t enabled;
  uint64_t faulted;
  uint64_t disarm_failed;
  uint64_t usb_available;
  uint64_t last_rearmed;
  uint64_t rearms;
  uint64_t failures;
  uint64_t fault_stage;
  uint64_t pending_deferrals;
  uint64_t unexpected_pending;
  uint64_t irq_dispatches;
  uint64_t catchup_dispatches;
  uint64_t fallback_dispatches;
  uint64_t skipped_dispatches;
  uint64_t fallback_progress;
  uint64_t fallback_idle;
} orgos_system_msi_mode_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_msi_mode_t info;
} orgos_system_msi_mode_result_t;
orgos_system_msi_mode_result_t orgos_system_get_msi_mode(void);

typedef struct {
  uint64_t samples;
  uint64_t total_us;
  uint64_t max_us;
} orgos_system_msi_timing_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_msi_timing_t info;
} orgos_system_msi_timing_result_t;
orgos_system_msi_timing_result_t orgos_system_get_msi_timing(void);

typedef struct {
  uint64_t fault_pending;
  uint64_t last_rearm_iman;
  uint64_t last_rearm_erdp;
  uint64_t fault_pending_valid;
  uint64_t rearm_valid;
} orgos_system_msi_mode_registers_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_msi_mode_registers_t info;
} orgos_system_msi_mode_registers_result_t;
orgos_system_msi_mode_registers_result_t orgos_system_get_msi_mode_registers(void);

typedef struct {
  uint64_t calls;
  uint64_t idle;
  uint64_t progress;
  uint64_t errors;
  uint64_t zero_us;
  uint64_t total_us;
  uint64_t max_us;
} orgos_system_event_dispatch_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_event_dispatch_t info;
} orgos_system_event_dispatch_result_t;
orgos_system_event_dispatch_result_t orgos_system_get_event_dispatch(void);

typedef struct {
  uint64_t foreground_events;
  uint64_t synchronous_events;
  uint64_t port_wait_events;
  uint64_t correlated_events;
  uint64_t uncorrelated_events;
  uint64_t foreground_samples;
  uint64_t synchronous_samples;
  uint64_t port_wait_samples;
  uint64_t latency_total_us;
  uint64_t latency_max_us;
  uint64_t foreground_latency_us;
  uint64_t synchronous_latency_us;
  uint64_t port_wait_latency_us;
} orgos_system_event_latency_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_event_latency_t info;
} orgos_system_event_latency_result_t;
orgos_system_event_latency_result_t orgos_system_get_event_latency(void);

typedef struct {
  uint64_t iman_pending;
  uint64_t ehb_busy;
  uint64_t both_clear;
  uint64_t state_failures;
  uint64_t post_checks;
  uint64_t post_idle;
  uint64_t post_progress;
  uint64_t post_failures;
  uint64_t post_irq_changes;
} orgos_system_msi_rearm_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_msi_rearm_t info;
} orgos_system_msi_rearm_result_t;
orgos_system_msi_rearm_result_t orgos_system_get_msi_rearm(void);


// Synchronous owner transition outcome, independent of IPC success.
typedef struct {
  uint64_t outcome;
  uint64_t requested;
  uint64_t mechanism_succeeded;
  uint64_t enabled;
  uint64_t faulted;
  uint64_t disarm_failed;
  uint64_t usb_available;
  uint64_t was_enabled;
  uint64_t fault_stage;
  uint64_t owner_us;
} orgos_system_msi_set_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_msi_set_t info;
} orgos_system_msi_set_result_t;
orgos_system_msi_set_result_t orgos_system_set_msi_mode(bool enabled);

// Instance-qualified, read-only supervisor evidence. No restart/control IPC.
typedef struct {
  uint64_t automatic;
  uint64_t phase;
  uint64_t degraded;
  uint64_t context;
  uint64_t instance;
  uint64_t required_grants;
  uint64_t assigned_grants;
  uint64_t attempts;
  uint64_t replacements;
  uint64_t terminations;
  uint64_t unexpected_total;
  uint64_t unexpected_window;
  uint64_t short_chain;
  uint64_t previous_instance;
  uint64_t previous_outcome;
  uint64_t previous_exit_valid;
  int32_t previous_exit_status;
  uint64_t last_launch;
  uint64_t stage_since;
  uint64_t admitted_at;
  uint64_t running_at;
  uint64_t next_start;
  uint64_t now;
  uint64_t reclamation;
  uint64_t terminal;
} orgos_system_supervisor_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_supervisor_t info;
} orgos_system_supervisor_result_t;
orgos_system_supervisor_result_t orgos_system_get_supervisor(void);
typedef struct {
  uint64_t context;
  uint64_t instance;
  uint64_t outcome;
  uint64_t termination;
  uint64_t completion;
  uint64_t exit_valid;
  int32_t exit_status;
  uint64_t admitted_at;
  uint64_t running_at;
  uint64_t ended_at;
  uint64_t reclamation;
  uint64_t terminal;
  uint64_t launch_result;
  uint64_t required_grants;
  uint64_t assigned_grants;
  uint64_t fault_valid;
  uint64_t timeout_valid;
  uint64_t context_state;
  uint64_t kernel_failures;
} orgos_system_supervisor_previous_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_supervisor_previous_t info;
} orgos_system_supervisor_previous_result_t;
orgos_system_supervisor_previous_result_t orgos_system_get_supervisor_previous(uint64_t instance);
typedef struct {
  uint64_t context;
  uint64_t instance;
  uint64_t vector;
  uint64_t pc;
  uint64_t sp;
  uint64_t esr;
  uint64_t spsr;
  uint64_t far_valid;
  uint64_t far;
  uint64_t entry;
} orgos_system_supervisor_fault_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_supervisor_fault_t info;
} orgos_system_supervisor_fault_result_t;
orgos_system_supervisor_fault_result_t orgos_system_get_supervisor_fault(uint64_t instance);
typedef struct {
  uint64_t context;
  uint64_t instance;
  uint64_t vector;
  uint64_t pc;
  uint64_t sp;
  uint64_t spsr;
  uint64_t entry;
  uint64_t started;
  uint64_t deadline;
  uint64_t irq_at;
  uint64_t continued_at;
  uint64_t ended_at;
} orgos_system_supervisor_timeout_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_supervisor_timeout_t info;
} orgos_system_supervisor_timeout_result_t;
orgos_system_supervisor_timeout_result_t orgos_system_get_supervisor_timeout(uint64_t instance);

// Copied historical evidence. Discover page zero, then retain all returned
// attribution words for later pages. STALE means discard the partial result.
typedef struct {
  uint64_t kind, index, instance, entry, token, page;
  uint64_t words[IPC_EVIDENCE_PAGE_WORDS];
} orgos_system_evidence_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_evidence_t info;
} orgos_system_evidence_result_t;
orgos_system_evidence_result_t orgos_system_get_evidence(
    orgos_system_evidence_t query);

// Discovery returns copied associations, never process-control capabilities.
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  uint64_t capacity, occupied, available;
} orgos_system_process_table_result_t;
orgos_system_process_table_result_t orgos_system_get_process_table(void);
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  uint32_t slot;
  uint64_t instance, state, space_allocated, space_corrupt;
} orgos_system_process_slot_result_t;
orgos_system_process_slot_result_t orgos_system_get_process_slot(uint32_t slot);
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  uint64_t count, capacity, boot_selector;
} orgos_system_catalogue_result_t;
orgos_system_catalogue_result_t orgos_system_get_catalogue(void);
typedef struct {
  uint64_t index, selector, boot_selected;
  char name[IPC_SYSTEM_APPLICATION_NAME_BYTES];
  unsigned char image[32];
  uint64_t entry, payload_bytes;
  uint64_t text_start, text_bytes, text_mapped;
  uint64_t constants_start, constants_bytes, constants_mapped;
  uint64_t data_start, data_bytes, bss_start, bss_bytes;
  uint64_t writable_start, writable_bytes, stack_start, stack_bytes;
} orgos_system_application_t;
typedef struct {
  orgos_system_call_t call;
  uint32_t result;
  orgos_system_application_t info;
} orgos_system_application_result_t;
orgos_system_application_result_t orgos_system_get_application(uint32_t index);
