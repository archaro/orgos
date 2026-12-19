#pragma once

#include <stdbool.h>
#include <orgos/runtime.h>
#include <usb_abi.h>

typedef struct {
  bool enabled;
  bool pending;
  bool last_result_valid;
  uint32_t attempts;
  uint32_t successes;
  uint32_t failures;
  uint32_t last_result;
} orgos_usb_auto_info_t;

typedef struct {
  orgos_status_t status;
  orgos_usb_auto_info_t info; // All zero/false on error.
} orgos_usb_auto_result_t;

// One read-only IPC call without terminal authority or retries. Malformed
// successful replies return EINVAL. Unfamiliar valid result codes survive.
orgos_usb_auto_result_t orgos_usb_get_auto_status(void);

// One canonical SET request, requiring an independent live USB policy grant.
// Success applies persistent policy, not hardware completion. No retries.
// EINVAL from a malformed successful reply can follow an applied change;
// an error is not a general rollback or unchanged-policy guarantee.
orgos_status_t orgos_usb_set_auto_enabled(bool enabled);

#include <orgos/observation.h>

typedef struct {
  uint64_t version;
  uint64_t max_slots;
  uint64_t max_interrupters;
  uint64_t max_ports;
  uint64_t capability_bytes;
  uint64_t memory_decode;
  uint64_t bus_master;
  uint64_t halted;
  uint64_t not_ready;
  uint64_t address_64bit;
} orgos_usb_controller_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_controller_t info;
} orgos_usb_controller_result_t;
orgos_usb_controller_result_t orgos_usb_get_controller(void);

typedef struct {
  uint64_t pci_command;
  uint64_t runtime_offset;
  uint64_t doorbell_offset;
  uint64_t command;
  uint64_t status;
  uint64_t pagesize;
  uint64_t config;
  uint64_t command_ring;
  uint64_t dcbaa;
  uint64_t hccparams1;
} orgos_usb_controller_raw_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_controller_raw_t info;
} orgos_usb_controller_raw_result_t;
orgos_usb_controller_raw_result_t orgos_usb_get_controller_raw(void);

typedef struct {
  uint64_t port_changes;
  uint64_t last_port;
  uint64_t command_events;
  uint64_t transfer_events;
  uint64_t read_errors;
  uint64_t unhandled_events;
  uint64_t unsupported_events;
  uint64_t unmatched_events;
  uint64_t duplicate_events;
  uint64_t port_queue_depth;
  uint64_t port_queue_peak;
  uint64_t port_queue_overflows;
  uint64_t service_calls;
  uint64_t service_events;
  uint64_t sync_in_services;
  uint64_t service_failures;
  uint64_t processed;
  uint64_t failures;
  uint64_t root_fault;
} orgos_usb_events_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_events_t info;
} orgos_usb_events_result_t;
orgos_usb_events_result_t orgos_usb_get_events(void);

typedef struct {
  uint64_t last_status;
  uint64_t last_control;
  uint64_t unhandled_parameter;
  uint64_t unhandled_status;
  uint64_t unhandled_control;
  uint64_t last_portsc;
  uint64_t last_completion;
} orgos_usb_event_raw_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_event_raw_t info;
} orgos_usb_event_raw_result_t;
orgos_usb_event_raw_result_t orgos_usb_get_event_raw(void);

typedef struct {
  uint64_t index;
  uint64_t major;
  uint64_t minor;
  uint64_t name;
  uint64_t first_port;
  uint64_t port_count;
  uint64_t slot_type;
  uint64_t speed_ids;
} orgos_usb_protocol_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_protocol_t info;
} orgos_usb_protocol_result_t;
orgos_usb_protocol_result_t orgos_usb_get_protocol(uint32_t index);

typedef struct {
  uint64_t index;
  uint64_t port;
  uint64_t speed;
  uint64_t link;
  uint64_t connected;
  uint64_t enabled;
  uint64_t overcurrent;
  uint64_t resetting;
  uint64_t powered;
  uint64_t connect_change;
  uint64_t enable_change;
  uint64_t warm_reset_change;
  uint64_t overcurrent_change;
  uint64_t reset_change;
  uint64_t link_change;
  uint64_t config_error_change;
} orgos_usb_root_port_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_root_port_t info;
} orgos_usb_root_port_result_t;
orgos_usb_root_port_result_t orgos_usb_get_root_port(uint32_t index);

typedef struct {
  uint64_t index;
  uint64_t port;
  uint64_t portsc;
} orgos_usb_root_port_raw_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_root_port_raw_t info;
} orgos_usb_root_port_raw_result_t;
orgos_usb_root_port_raw_result_t orgos_usb_get_root_port_raw(uint32_t index);

typedef struct {
  uint64_t index;
  uint64_t incarnation;
  uint64_t generation;
  uint64_t root_port;
  uint64_t parent_slot;
  uint64_t parent_port;
  uint64_t slot;
  uint64_t address;
  uint64_t vendor;
  uint64_t product;
  uint64_t speed;
  uint64_t state;
  uint64_t attempted;
  uint64_t enumerated;
} orgos_usb_device_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_device_t info;
} orgos_usb_device_result_t;
orgos_usb_device_result_t orgos_usb_get_device(uint32_t index);

typedef struct {
  uint64_t index;
  uint64_t incarnation;
  uint64_t generation;
  uint64_t result;
  uint64_t detail;
  uint64_t hub_ports;
  uint64_t hub_port;
  uint64_t speed;
  uint64_t slot;
  uint64_t address;
  uint64_t vendor;
  uint64_t product;
  uint64_t quirks;
  uint64_t config_length;
  uint64_t stage;
  uint64_t slot_attempted;
  uint64_t slot_confirmed;
  uint64_t prepare_attempted;
  uint64_t address_attempted;
  uint64_t bulk_attempted;
  uint64_t ep0_failed;
  uint64_t ep0_result;
} orgos_usb_enumeration_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_enumeration_t info;
} orgos_usb_enumeration_result_t;
orgos_usb_enumeration_result_t orgos_usb_get_enumeration(uint32_t index, uint64_t incarnation);

typedef struct {
  uint64_t index;
  uint64_t incarnation;
  uint64_t generation;
  uint64_t configuration;
  uint64_t interface;
  uint64_t alternate;
  uint64_t bulk_in;
  uint64_t bulk_out;
  uint64_t in_cables;
  uint64_t out_cables;
  uint64_t in_mps;
  uint64_t out_mps;
  uint64_t midi_found;
  uint64_t in_found;
  uint64_t out_found;
} orgos_usb_enumeration_midi_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_enumeration_midi_t info;
} orgos_usb_enumeration_midi_result_t;
orgos_usb_enumeration_midi_result_t orgos_usb_get_enumeration_midi(uint32_t index, uint64_t incarnation);

typedef struct {
  uint64_t state;
  uint64_t slot;
  uint64_t endpoint;
  uint64_t completion;
  uint64_t length;
  uint64_t changes;
  uint64_t transfer_trb;
  uint64_t notifications;
  uint64_t ring_wraps;
} orgos_usb_hub_notification_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_hub_notification_t info;
} orgos_usb_hub_notification_result_t;
orgos_usb_hub_notification_result_t orgos_usb_get_hub_notification(void);

typedef struct {
  uint64_t index;
  uint64_t port;
  uint64_t sequence;
  uint64_t observed_us;
  uint64_t epoch;
  uint64_t status;
  uint64_t change;
} orgos_usb_hub_cached_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_hub_cached_t info;
} orgos_usb_hub_cached_result_t;
orgos_usb_hub_cached_result_t orgos_usb_get_hub_cached(uint32_t index);

typedef struct {
  uint64_t oldest;
  uint64_t latest;
  uint64_t retained;
  uint64_t displaced;
  uint64_t exhausted;
  uint64_t recorded;
  uint64_t consumed;
  uint64_t dropped;
  uint64_t acknowledgements;
  uint64_t errors;
  uint64_t queued;
  uint64_t last_error_port;
  uint64_t failed;
} orgos_usb_history_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_history_t info;
} orgos_usb_history_result_t;
orgos_usb_history_result_t orgos_usb_get_history(void);

typedef struct {
  uint64_t sequence;
  uint64_t observed_us;
  uint64_t epoch;
  uint64_t port;
  uint64_t status;
  uint64_t change;
} orgos_usb_history_record_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_history_record_t info;
} orgos_usb_history_record_result_t;
orgos_usb_history_record_result_t orgos_usb_get_history_record(uint64_t sequence);

typedef struct {
  uint64_t downstream_capacity;
  uint64_t downstream_free;
  uint64_t downstream_owned;
  uint64_t assigned_slots;
  uint64_t pending_slots;
  uint64_t controller_pages;
  uint64_t hub_pages;
  uint64_t downstream_pages;
  uint64_t waiter_capacity;
  uint64_t active_waiters;
  uint64_t completed_waiters;
  uint64_t controller_running;
  uint64_t command_outstanding;
  uint64_t command_ring_failed;
  uint64_t dispatch_failed;
} orgos_usb_resources_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_resources_t info;
} orgos_usb_resources_result_t;
orgos_usb_resources_result_t orgos_usb_get_resources(void);

typedef struct {
  uint64_t command_waiters;
  uint64_t hub_waiters;
  uint64_t downstream_waiters;
  uint64_t orphan_waiters;
  uint64_t waiter_high_water;
  uint64_t command_reserve;
  uint64_t capacity_rejections;
  uint64_t duplicate_rejections;
  uint64_t invalid_rejections;
} orgos_usb_resource_detail_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_resource_detail_t info;
} orgos_usb_resource_detail_result_t;
orgos_usb_resource_detail_result_t orgos_usb_get_resource_detail(void);

typedef struct {
  uint64_t generation;
  uint64_t slot;
  uint64_t active_waiters;
  uint64_t quiesced;
  uint64_t ep0_active;
  uint64_t ep0_failed;
  uint64_t ep0_submitted;
  uint64_t ep0_complete;
  uint64_t ep0_code;
  uint64_t ep0_uncertain;
  uint64_t ep0_late;
  uint64_t ep0_state_valid;
  uint64_t ep0_state;
  uint64_t out_active;
  uint64_t out_waiter_pending;
  uint64_t in_started;
  uint64_t in_pending;
  uint64_t in_completed;
  uint64_t in_failed;
  uint64_t in_code;
  uint64_t endpoint_states_valid;
  uint64_t in_state;
  uint64_t out_state;
} orgos_usb_transfers_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_transfers_t info;
} orgos_usb_transfers_result_t;
orgos_usb_transfers_result_t orgos_usb_get_transfers(uint32_t generation);

typedef struct {
  uint64_t generation;
  uint64_t slot;
  uint64_t started;
  uint64_t failed;
  uint64_t paused;
  uint64_t queue_depth;
  uint64_t queue_peak;
  uint64_t pauses;
  uint64_t ring_wraps;
  uint64_t transfers;
  uint64_t bytes;
  uint64_t last_completion;
  uint64_t last_arm_result;
} orgos_usb_midi_in_transport_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_midi_in_transport_t info;
} orgos_usb_midi_in_transport_result_t;
orgos_usb_midi_in_transport_result_t orgos_usb_get_midi_in_transport(uint32_t generation);

typedef struct {
  uint64_t pending;
  uint64_t next_port;
  uint64_t cached_valid;
  uint64_t observed_us;
  uint64_t observed_pending;
  uint64_t observed_next;
  uint64_t eligible;
  uint64_t record_ready;
  uint64_t selected;
  uint64_t free_contexts;
  uint64_t waiter_headroom;
  uint64_t resources_ready;
  uint64_t would_admit;
} orgos_usb_auto_ports_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_auto_ports_t info;
} orgos_usb_auto_ports_result_t;
orgos_usb_auto_ports_result_t orgos_usb_get_auto_ports(void);

typedef struct {
  uint64_t index;
  uint64_t port;
  uint64_t pending;
  uint64_t epoch;
  uint64_t cached_valid;
  uint64_t observed_epoch;
  uint64_t observed_us;
  uint64_t result;
  uint64_t status;
  uint64_t change;
  uint64_t generation;
  uint64_t slot;
} orgos_usb_auto_port_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_auto_port_t info;
} orgos_usb_auto_port_result_t;
orgos_usb_auto_port_result_t orgos_usb_get_auto_port(uint32_t index);

typedef struct {
  uint64_t generation;
  uint64_t result;
  uint64_t slot;
  uint64_t ep0_submitted;
  uint64_t ep0_complete;
  uint64_t ep0_code;
  uint64_t ep0_state_valid;
  uint64_t ep0_state;
  uint64_t ep0_late;
} orgos_usb_recovery_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_recovery_t info;
} orgos_usb_recovery_result_t;
orgos_usb_recovery_result_t orgos_usb_get_recovery(uint32_t generation);

typedef struct {
  uint64_t generation;
  uint64_t next;
  uint64_t slot;
  uint64_t waiters;
  uint64_t quiesced;
  uint64_t disabled;
  uint64_t cleaned;
  uint64_t in_started;
  uint64_t in_pending;
  uint64_t in_completed;
  uint64_t executor_valid;
  uint64_t executor_state;
  uint64_t last_action;
  uint64_t steps;
  uint64_t last_result;
  uint64_t succeeded;
  uint64_t fault;
  uint64_t executor_slot;
  uint64_t command_result;
  uint64_t completion;
  uint64_t observed_generation;
} orgos_usb_lifecycle_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_lifecycle_t info;
} orgos_usb_lifecycle_result_t;
orgos_usb_lifecycle_result_t orgos_usb_get_lifecycle(uint32_t generation);

// Retained internal USB 2.0 hub identity, with current service health.
typedef struct {
  uint64_t root_port, slot, address, speed, downstream_ports, available;
} orgos_usb_hub_topology_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_hub_topology_t info;
} orgos_usb_hub_topology_result_t;
orgos_usb_hub_topology_result_t orgos_usb_get_hub_topology(void);

// Cached target identity. Index 4/zero incarnation/generation means no record.
typedef struct {
  uint32_t port, epoch, index, generation;
  uint64_t incarnation;
  bool available;
} orgos_usb_request_target_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_request_target_t info;
} orgos_usb_request_target_result_t;
orgos_usb_request_target_result_t orgos_usb_get_request_target(uint32_t port);
typedef struct {
  orgos_observation_call_t call;
  uint32_t result, admission, port, reason;
  uint64_t id;
} orgos_usb_request_submit_result_t;
orgos_usb_request_submit_result_t orgos_usb_request_enumeration(
    const orgos_usb_request_target_t *target);
orgos_usb_request_submit_result_t orgos_usb_request_recovery(
    const orgos_usb_request_target_t *target);
orgos_usb_request_submit_result_t orgos_usb_request_hub_refresh(
    const orgos_usb_request_target_t *target);
orgos_usb_request_submit_result_t orgos_usb_request_lifecycle_refresh(
    const orgos_usb_request_target_t *target);

typedef struct {
  uint64_t id;
  uint64_t port;
  uint64_t operation;
  uint64_t state;
  uint64_t outcome;
  uint64_t requester_context;
  uint64_t requester_instance;
  uint64_t expected_epoch;
  uint64_t expected_index;
  uint64_t expected_incarnation;
  uint64_t expected_generation;
  uint64_t queued_us;
  uint64_t started_us;
  uint64_t finished_us;
  uint64_t replacements;
  uint64_t unacknowledged_displacements;
  uint64_t acknowledged;
  uint64_t owner_entered;
  uint64_t subsystem_result;
  uint64_t detail;
  uint64_t progress;
  uint64_t observed_index;
  uint64_t observed_incarnation;
  uint64_t observed_generation;
  uint64_t observation_us;
  uint64_t status;
  uint64_t change;
  uint64_t notification_sequence;
  uint64_t notification_status;
  uint64_t notification_change;
  uint64_t connection_owner;
} orgos_usb_request_info_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_request_info_t info;
} orgos_usb_request_info_result_t;
orgos_usb_request_info_result_t orgos_usb_inspect_request(uint32_t port, uint64_t id);
orgos_usb_request_info_result_t orgos_usb_discover_request(uint32_t port);
typedef struct {
  orgos_observation_call_t call;
  uint32_t result, outcome, port;
  uint64_t id;
} orgos_usb_request_ack_result_t;
orgos_usb_request_ack_result_t orgos_usb_acknowledge_request(uint32_t port, uint64_t id);
typedef struct {
  uint64_t id, submission_us, admission_delay_us, owner_us;
  uint64_t completion_to_inspection_us, inspected, maximum_midi_gap_us;
  uint64_t midi_passes, maximum_midi_gap_valid;
} orgos_usb_request_timing_t;
typedef struct {
  orgos_observation_call_t call;
  uint32_t result;
  orgos_usb_request_timing_t info;
} orgos_usb_request_timing_result_t;
orgos_usb_request_timing_result_t orgos_usb_get_request_timing(uint32_t port, uint64_t id);
